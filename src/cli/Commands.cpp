#include <cli/Commands.h>
#include <cli/Report.h>

#include <application/BuildService.h>
#include <application/InspectService.h>
#include <application/Planner.h>
#include <application/SupportService.h>
#include <application/SyncService.h>
#include <artifact/Cache.h>
#include <composition/Registry.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>
#include <registry/Registry.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <optional>
#include <print>

namespace anpcx
{
	namespace
	{
		enum class CliCommand : std::uint8_t
		{
			Init,
			Inspect,
			Doctor,
			Env,
			Cache,
			Add,
			Remove,
			Sync,
			Lock,
			Update,
			Clean,
			Build,
			Run,
			Test,
			Profile,
			Plan,
			Support
		};

		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr double BytesPerMib{ 1048576.0 };

		constexpr std::string_view Help{ R"(anpcx - fast, zero-migration driver for C and C++ builds

usage: anpcx <command> [options]

  init [name]            create a new project (anpcx.toml, src/main.cpp); --provider is kept in it
  inspect                describe the project without running anything
  plan                   show what `build` would use, without running it
  support                list providers, build systems, generators, caches and compilers
  add <pkg[@version]>    add a dependency and install it    (anpcx projects)
  remove <pkg>           remove a dependency                (anpcx projects)
  sync                   install dependencies
  lock | update          write anpcx.lock, keeping | re-resolving versions
  build                  configure if needed, then build
  run [file.cpp] [-- args]   build and run a target or a single file
  test                   build, then run ctest
  profile build          build and report where the time went
  clean                  remove Anpcx build directories
  cache stats | clean    show or clear caches
  doctor | env           show tools and environment

options:
  --release, --debug     build type
  --preset <name>        CMake configure preset
  --build-dir <dir>      use your own build directory (never wiped)
  --target <name>        build or run one target
  --provider <name>      package manager (see `anpcx support`), or none: leave them to the build
  --system <name>        cmake or meson
  --generator <name>     CMake generator
  -D<VAR=value>          pass a definition to CMake
  -j <n>                 parallel jobs
  --with <pkg[@version]> dependency for single-file run
  --locked               fail instead of changing anpcx.lock
  --offline              install packages from the local caches only
  --refresh              run the package manager even when nothing changed
  --no-sync              add, remove: only edit anpcx.toml
  --frozen               --locked and --offline
  --no-cache             do not add a compiler cache
  --json                 machine-readable output (build, inspect, profile, doctor, plan, support)

exit codes: 0 ok, 1 build or test failed, 2 usage, 3 project/environment, 4 not implemented
)" };

		std::vector<std::string> Operands(const Options& options)
		{
			return { options.words.begin() + 1, options.words.end() };
		}

		// Flushes first so the child's output does not overtake ours.
		Result<int> RunProgram(const fs::path& program, const std::vector<std::string>& arguments)
		{
			std::vector<std::string> command{ program.string() };
			command.insert(command.end(), arguments.begin(), arguments.end());
			std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
			return Run({ .arguments = command });
		}

		Result<int> Init(const Options& options, CliCommand /*command*/)
		{
			const auto operands = Operands(options);
			const auto current = fs::current_path();
			const auto directory = operands.empty() ? current : current / operands.front();
			const auto name = operands.empty() ? current.filename().string() : operands.front();
			if (!IsValidName(name))
			{
				return Fail("'" + name + "' is not a valid project name; use `anpcx init <name>`", ErrorKind::Usage);
			}
			const auto& provider = options.build.components.provider;
			const auto isKnown = [&](const ProviderEntry& entry) {
				return (entry.descriptor.id.value == provider) && entry.descriptor.traits.Has(ProviderTrait::Requirements);
			};
			if (!provider.empty() && std::ranges::none_of(DefaultComponents().providers, isKnown))
			{
				return Fail(
				    "--provider is " +
				        Choices(
				            DefaultComponents().providers,
				            [](const ProviderEntry& entry) {
					            return entry.descriptor.traits.Has(ProviderTrait::Requirements);
				            }),
				    ErrorKind::Usage);
			}
			const auto package = provider.empty() ? std::string{} : "[package]\nprovider = \"" + provider + "\"\n\n";
			for (const auto* const file : { "anpcx.toml", "CMakeLists.txt" })
			{
				if (fs::exists(directory / file))
				{
					return Fail(std::string{ file } + " already exists; `anpcx build` works as it is");
				}
			}
			ANPCX_CHECK(WriteFile(
			    directory / "anpcx.toml",
			    "[project]\nname = \"" + name + "\"\nversion = \"0.1.0\"\nstandard = 23\n\n" + package + "[dependencies]\n"));
			if (!fs::exists(directory / "src/main.cpp"))
			{
				ANPCX_CHECK(WriteFile(directory / "src/main.cpp", "#include <cstdio>\n\nint main()\n{\n\tstd::puts(\"Hello from " + name + "\");\n}\n"));
			}
			std::println("created {}", (directory / "anpcx.toml").string());
			return 0;
		}

		Result<int> Inspect(const Options& options, CliCommand /*command*/)
		{
			const auto text = InspectJson(DefaultComponents(), fs::current_path());
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", text);
				return 0;
			}
			const auto parsed = Json::parse(text);
			for (const auto& [key, value] : parsed.items())
			{
				if (!value.is_array() || !value.empty())
				{
					std::println("{}: {}", key, value.is_string() ? value.get<std::string>() : value.dump());
				}
			}
			return 0;
		}

		Json DescribeTool(const std::string& tool)
		{
			const auto path = Which(tool);
			if (!path)
			{
				return nullptr;
			}
			std::string output;
			const auto status = Run({ .arguments = { path->string(), "--version" }, .capture = &output });
			return { { "path", path->string() }, { "version", status ? output.substr(0, output.find('\n')) : "" } };
		}

		Result<int> Doctor(const Options& options, CliCommand /*command*/)
		{
			const auto& components = DefaultComponents();
			EnsureCompiler(components, Language::Cxx);
			const auto candidates = CompilerNames(components, Language::Cxx);
			const auto found = std::ranges::find_if(candidates, [](const auto& name) { return Which(name).has_value(); });
			const auto compiler = (found == candidates.end()) ? candidates.front() : *found;
			std::vector<std::string> names{ compiler };
			// The first build system is the one an anpcx.toml project cannot do without.
			const std::vector<std::string> required{ compiler,
				                                     std::string{ components.systems.front().descriptor.executables.front() } };
			const auto add = [&](const auto& descriptor) {
				names.insert(names.end(), descriptor.executables.begin(), descriptor.executables.end());
			};
			for (const auto& system : components.systems) { add(system.descriptor); }
			for (const auto& provider : components.providers) { add(provider.descriptor); }
			for (const auto& generator : components.generators)
			{
				if (generator.command != nullptr)
				{
					add(generator.descriptor);
				}
			}
			for (const auto& cache : components.caches) { add(cache.descriptor); }
			Json tools = Json::object();
			for (const auto& tool : names) { tools[tool] = DescribeTool(tool); }
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", tools.dump(2));
				return 0;
			}
			for (const auto& [tool, info] : tools.items())
			{
				const auto text = info.is_null() ? std::string{ "not found" } :
				                                   info.value("version", "") + "  " + info.value("path", "");
				std::println("{:10} {}", tool, text);
			}
			const auto isUsable =
			    std::ranges::none_of(required, [&](const auto& tool) { return tools.at(tool).is_null(); });
			return isUsable ? 0 : static_cast<int>(ErrorKind::Environment);
		}

		Result<int> ShowEnvironment(const Options& /*options*/, CliCommand /*command*/)
		{
			std::println("ANPCX_CACHE_DIR={}", CacheRoot().string());
			for (const auto* const name : { "CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CMAKE_GENERATOR" })
			{
				std::println("{}={}", name, GetEnvironment(name));
			}
			for (const auto& entry : DefaultComponents().providers)
			{
				const auto& provider = entry.descriptor;
				if (!provider.homeVariable.empty())
				{
					std::println("{}={}", provider.homeVariable, GetEnvironment(std::string{ provider.homeVariable }));
				}
			}
			return 0;
		}

		Result<int> CacheStats()
		{
			std::println("anpcx cache: {} ({:.1f} MiB)", CacheRoot().string(), static_cast<double>(CacheBytes()) / BytesPerMib);
			for (const auto& cache : DefaultComponents().caches)
			{
				if (cache.reportArgument.empty())
				{
					continue;
				}
				const auto program = Which(cache.descriptor.executables.front());
				if (!program)
				{
					std::println("{}: not installed", cache.descriptor.id.value);
					return 0;
				}
				return RunProgram(*program, { std::string{ cache.reportArgument } });
			}
			return 0;
		}

		Result<int> Cache(const Options& options, CliCommand /*command*/)
		{
			const auto operands = Operands(options);
			if (operands == std::vector<std::string>{ "stats" })
			{
				return CacheStats();
			}
			if (operands != std::vector<std::string>{ "clean" })
			{
				return Fail("usage: anpcx cache stats|clean", ErrorKind::Usage);
			}
			ANPCX_CHECK(ClearCache());
			std::println("cleared {} (ccache and Conan caches are left to their own tools)", CacheRoot().string());
			return 0;
		}

		// Installs what an edited anpcx.toml asks for, or puts the manifest that worked back.
		Result<> InstallOrRestore(const Options& options, const Project& project, const std::string& before, const std::string& text)
		{
			const auto file = project.root / "anpcx.toml";
			ANPCX_TRY(changed, FindProject(DefaultComponents(), project.root));
			const auto synchronized = SynchronizeProject(DefaultComponents(), changed, options.build);
			if (!synchronized)
			{
				// Back to the manifest that worked, unless someone else changed it meanwhile.
				ANPCX_TRY(again, FileLock::Acquire(project.state / "lock"));
				static_cast<void>(again); // held to the end of the scope
				const auto isOurs = ReadFile(file) == text;
				if (isOurs)
				{
					ANPCX_CHECK(WriteFile(file, before));
				}
				return Fail(
				    synchronized.error().message + "; anpcx.toml was " +
				        (isOurs ? "left as it was" : "changed by someone else meanwhile") + " (--no-sync edits it without installing)",
				    synchronized.error().kind);
			}
			return {};
		}

		Result<int> EditDependencies(const Options& options, const CliCommand command)
		{
			const auto isAdding = command == CliCommand::Add;
			const auto operands = Operands(options);
			if (operands.empty())
			{
				return Fail("usage: anpcx " + options.words.front() + " <package>...", ErrorKind::Usage);
			}
			ANPCX_TRY(project, FindProject(DefaultComponents(), fs::current_path()));
			if (!project.IsGenerated())
			{
				return Fail("this project declares dependencies itself; edit its conanfile or vcpkg.json instead");
			}
			ANPCX_CHECK(PrepareState(project));
			const auto file = project.root / "anpcx.toml";
			// Reading and rewriting under one lock, or parallel edits lose each other's packages.
			std::optional<FileLock> lock;
			ANPCX_TRY(acquired, FileLock::Acquire(project.state / "lock"));
			lock = std::move(acquired);
			const auto before = ReadFile(file).value_or("");
			auto text = before;
			for (const auto& spec : operands)
			{
				ANPCX_TRY(package, ParsePackageSpec(spec));
				if (!isAdding && !ParseManifest(text).value_or(Manifest{}).dependencies.contains(package.name))
				{
					return Fail(package.name + " is not a dependency");
				}
				ANPCX_TRY(edited, EditDependency(text, package.name, isAdding ? std::optional{ package.version } : std::nullopt));
				text = std::move(edited);
			}
			ANPCX_CHECK(WriteFile(file, text));
			lock.reset(); // the installation takes it itself
			if (options.sync == SyncPolicy::None)
			{
				std::println("updated {}; run `anpcx sync` or `anpcx build`", file.string());
				return 0;
			}
			ANPCX_CHECK(InstallOrRestore(options, project, before, text));
			std::println("updated {}", file.string());
			return 0;
		}

		void PrintNotes(const std::vector<std::string>& notes)
		{
			for (const auto& note : notes) { std::println(stderr, "anpcx: {}", note); }
		}

		Result<Project> CurrentProject()
		{
			const auto current = fs::current_path();
			ANPCX_TRY(project, FindProject(DefaultComponents(), current));
			if (project.root != current)
			{
				std::println(stderr, "anpcx: project {}", project.root.string());
			}
			return project;
		}

		// `sync`, `lock` and `update`.
		Result<int> Dependency(const Options& options, const CliCommand command)
		{
			ANPCX_TRY(project, CurrentProject());
			// What was decided on the way, e.g. a manifest that is left out.
			if (const auto plan = Resolve(DefaultComponents(), project, options.build))
			{
				PrintNotes(plan->notes);
			}
			if (command == CliCommand::Sync)
			{
				ANPCX_TRY(synchronized, SynchronizeProject(DefaultComponents(), project, options.build));
				if (synchronized)
				{
					const auto type = ToString(synchronized->buildType);
					std::println("synced {} direct dependencies{}", synchronized->dependencies, type.empty() ? "" : std::format(" ({})", type));
					return 0;
				}
			}
			else
			{
				ANPCX_TRY(lockfile, LockProject(DefaultComponents(), project, options.build, (command == CliCommand::Lock) ? PinPolicy::Keep : PinPolicy::Resolve));
				if (lockfile)
				{
					std::println("versions are locked in {}", lockfile->string());
					return 0;
				}
			}
			std::println("no dependencies managed by anpcx");
			return 0;
		}

		Result<int> Clean(const Options& options, CliCommand /*command*/)
		{
			if (!options.build.buildDirectory.empty())
			{
				return Fail("anpcx never deletes a --build-dir; remove it yourself", ErrorKind::Usage);
			}
			ANPCX_TRY(project, CurrentProject());
			ANPCX_CHECK(PrepareState(project));
			ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock")); // waits for a running build
			static_cast<void>(lock);                                    // held to the end of the scope
			std::error_code error;
			fs::remove_all(project.state / "build", error);
			if (error)
			{
				return Fail("cannot clean: " + error.message());
			}
			std::println("removed {}", (project.state / "build").string());
			return 0;
		}

		// A single file: everything goes to the Anpcx cache; nothing is written next to the file.
		Result<int> RunFile(const Options& options)
		{
			const auto& build = options.build;
			const auto& chosen = build.components;
			if (!build.preset.empty() || !build.target.empty() || !build.buildDirectory.empty() ||
			    !chosen.system.empty() || !chosen.generator.empty())
			{
				return Fail("--preset, --target, --build-dir, --system and --generator do not apply to a single file", ErrorKind::Usage);
			}
			ANPCX_TRY(report, BuildFile(DefaultComponents(), Operands(options).front(), options.packages, build));
			return RunProgram(report.executable, options.passthrough);
		}


		// What a build would do. Reads only.
		Result<int> ShowPlan(const Options& options, CliCommand /*command*/)
		{
			ANPCX_TRY(project, CurrentProject());
			ANPCX_TRY(plan, MakePlan(DefaultComponents(), project, options.build));
			const auto provider = (plan.provider == nullptr) ? std::string_view{} : plan.provider->descriptor.id.value;
			const auto cache = (plan.cache.entry == nullptr) ? std::string_view{} : plan.cache.entry->descriptor.id.value;
			std::string generator{ "delegated" };
			if (const auto* const registered = std::get_if<RegisteredGenerator>(&plan.generator))
			{
				generator = registered->name;
			}
			else if (const auto* const native = std::get_if<NativeGenerator>(&plan.generator))
			{
				generator = native->name;
			}
			const Json json{ { "project", project.root.string() },
				             { "system", plan.system->descriptor.id.value },
				             { "provider", provider },
				             { "generator", generator },
				             { "compiler", "delegated" },
				             { "compilerCache", cache },
				             { "buildType", ToString(plan.options.configuration.buildType) } };
			if (options.format == OutputFormat::Json)
			{
				auto report = json;
				report["notes"] = plan.notes;
				std::println("{}", report.dump(2));
				return 0;
			}
			for (const auto& [key, value] : json.items())
			{
				const auto text = value.get<std::string>();
				std::println("{:14} {}", key, text.empty() ? std::string{ "-" } : text);
			}
			PrintNotes(plan.notes);
			return 0;
		}

		Result<int> Support(const Options& options, CliCommand /*command*/)
		{
			const auto report = DescribeSupport(DefaultComponents());
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", ToJson(report));
			}
			else
			{
				PrintSupport(report);
			}
			return 0;
		}

		Result<int> BuildProject(const Options& options, const CliCommand command)
		{
			if ((command == CliCommand::Profile) && (Operands(options) != std::vector<std::string>{ "build" }))
			{
				return Fail("usage: anpcx profile build", ErrorKind::Usage);
			}
			ANPCX_TRY(project, CurrentProject());
			if ((command == CliCommand::Test) && project.IsGenerated())
			{
				return Fail("tests are not supported for anpcx.toml projects yet", ErrorKind::NotImplemented);
			}
			const auto& components = DefaultComponents();
			ANPCX_TRY(plan, MakePlan(components, project, options.build));
			const auto& system = plan.system->descriptor;
			if ((command == CliCommand::Test) && (plan.system->test == nullptr))
			{
				return Fail(std::string{ system.name } + " tests are not implemented", ErrorKind::NotImplemented);
			}
			if ((command == CliCommand::Run) && (plan.system->findExecutable == nullptr))
			{
				return Fail("`anpcx run` is not implemented for " + std::string{ system.name } + " projects", ErrorKind::NotImplemented);
			}
			PrintNotes(plan.notes);
			ANPCX_TRY(report, Execute(components, plan));
			PrintNotes(report.notes);
			if ((options.format == OutputFormat::Json) && ((command == CliCommand::Build) || (command == CliCommand::Profile)))
			{
				std::println("{}", ToJson(report));
				return 0;
			}
			if (command == CliCommand::Profile)
			{
				PrintProfile(report);
				return 0;
			}
			std::println(stderr, "{}", Summary(report));
			if (command == CliCommand::Test)
			{
				return plan.system->test(report, plan.options, options.passthrough);
			}
			if (command == CliCommand::Run)
			{
				ANPCX_TRY(program, plan.system->findExecutable(report, plan.options.target));
				return RunProgram(program, options.passthrough);
			}
			return 0;
		}

		struct Entry
		{
			std::string_view name;
			CliCommand command;
			Result<int> (*handler)(const Options&, CliCommand);
		};

		constexpr std::array Commands{ Entry{ .name = "init", .command = CliCommand::Init, .handler = Init },
			                           Entry{ .name = "inspect", .command = CliCommand::Inspect, .handler = Inspect },
			                           Entry{ .name = "plan", .command = CliCommand::Plan, .handler = ShowPlan },
			                           Entry{ .name = "support", .command = CliCommand::Support, .handler = Support },
			                           Entry{ .name = "doctor", .command = CliCommand::Doctor, .handler = Doctor },
			                           Entry{ .name = "env", .command = CliCommand::Env, .handler = ShowEnvironment },
			                           Entry{ .name = "cache", .command = CliCommand::Cache, .handler = Cache },
			                           Entry{ .name = "add", .command = CliCommand::Add, .handler = EditDependencies },
			                           Entry{ .name = "remove", .command = CliCommand::Remove, .handler = EditDependencies },
			                           Entry{ .name = "sync", .command = CliCommand::Sync, .handler = Dependency },
			                           Entry{ .name = "lock", .command = CliCommand::Lock, .handler = Dependency },
			                           Entry{ .name = "update", .command = CliCommand::Update, .handler = Dependency },
			                           Entry{ .name = "clean", .command = CliCommand::Clean, .handler = Clean },
			                           Entry{ .name = "build", .command = CliCommand::Build, .handler = BuildProject },
			                           Entry{ .name = "run", .command = CliCommand::Run, .handler = BuildProject },
			                           Entry{ .name = "test", .command = CliCommand::Test, .handler = BuildProject },
			                           Entry{ .name = "profile", .command = CliCommand::Profile, .handler = BuildProject } };

		constexpr std::array Planned{ std::string_view{ "tree" },      std::string_view{ "why" },
			                          std::string_view{ "bench" },     std::string_view{ "optimize" },
			                          std::string_view{ "toolchain" }, std::string_view{ "self" } };
	}

	Result<int> RunCommand(Options options)
	{
		if (options.words.empty() || (options.words.front() == "help"))
		{
			std::print("{}", Help);
			return 0;
		}
		const auto name = options.words.front();
		if (name == "version")
		{
			std::println("anpcx {}", ANPCX_VERSION);
			return 0;
		}
		const auto isRunningFile = (name == "run") && (options.words.size() > 1);
		if (!options.packages.empty() && !isRunningFile)
		{
			return Fail("--with only applies to `anpcx run <file>`", ErrorKind::Usage);
		}
		if ((options.format == OutputFormat::Json) || (name == "run"))
		{
			options.build.toolOutput = OutputRouting::Stderr;
		}
		if (isRunningFile)
		{
			return RunFile(options);
		}
		for (const auto& entry : Commands)
		{
			if (entry.name == name)
			{
				return entry.handler(options, entry.command);
			}
		}
		if (std::ranges::contains(Planned, name))
		{
			return Fail("`anpcx " + name + "` is not implemented yet", ErrorKind::NotImplemented);
		}
		return Fail("unknown command " + name + " (see `anpcx --help`)", ErrorKind::Usage);
	}
}
