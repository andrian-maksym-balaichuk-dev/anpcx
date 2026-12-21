#include <cli/Commands.h>

#include <cli/Report.h>
#include <cli/ToolCommands.h>
#include <cli/Tools.h>

#include <application/BuildService.h>
#include <application/InspectService.h>
#include <application/ManagedTools.h>
#include <application/Planner.h>
#include <application/SupportService.h>
#include <application/SyncService.h>
#include <application/ToolchainService.h>
#include <artifact/Cache.h>
#include <build/Definition.h>
#include <composition/Registry.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>
#include <registry/Registry.h>
#include <workspace/Import.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <format>
#include <optional>
#include <print>
#include <set>
#include <sstream>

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
			Support,
			Tree,
			Why,
			Bench,
			Optimize,
			Toolchain,
			Self,
			Completions,
			Install
		};

		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr double BytesPerMib{ 1048576.0 };
#ifdef _WIN32
		constexpr char PathListSeparator{ ';' };
#else
		constexpr char PathListSeparator{ ':' };
#endif

		constexpr std::string_view Help{ R"(anpcx - fast, zero-migration driver for C and C++ builds

usage: anpcx <command> [options]

  init [name]            create anpcx.toml: beside existing build files, for loose sources, or a new src/main.cpp;
                         --provider is kept in it
  inspect                describe the project without running anything
  plan                   show what `build` would use, without running it
  support                list providers, build systems, generators, caches and compilers
  add <pkg[@version]>    add a dependency and install it    (anpcx projects)
  remove <pkg>           remove a dependency                (anpcx projects)
  sync                   install dependencies
  tree                   show the dependency graph (--depth <n>, --invert, --package <name>)
  why <pkg>              show what requires a package
  why --rebuild          why a build would configure or compile; also --provider, --system,
                         --generator, --compiler, --configuration, --cache
  lock | update          write anpcx.lock, keeping | re-resolving versions
  build                  configure if needed, then build
  run [files] [-- args]      build and run a target, or a program of one or more source files
  test                   build, then run ctest
  install                build, then install below --prefix <dir>
  profile build          build and report where the time went
  bench <what>           time build, sync, run [file] or startup (--runs, --warmup, --save, --baseline)
                         build: --scenario noop|clean|configure|incremental, --compare <a>,<b>, --touch <file>
  optimize [--build]     suggest how to build faster (--dependencies, --memory); --apply <id> writes one
                         suggestion into anpcx.toml
  toolchain <action>     list, current, info, use, pin compilers (--global); install, remove, update
                         llvm, ninja and cmake
  self <action>          version, update (--check, --version <v>), rollback
  clean                  remove Anpcx build directories (--dry-run lists them)
  cache stats | clean    show or clear caches (--dry-run keeps them)
  completions <shell>    print completions for bash, zsh, fish or powershell
  <name> ...             a tool's own command, with env of its table in anpcx.toml; names are below
  doctor | env           show tools and environment

options:
  --release, --debug     build type
  --preset <name>        CMake configure preset
  --build-dir <dir>      use your own build directory (never wiped)
  --target <name>        build or run one target
  --all                  clean: every environment's build directories, not only the current one
  --env <name>           use [environments.<name>] of anpcx.toml
  --compiler <spec>      clang, clang@21, gcc@15.1 or the path of a C++ compiler, for this command
  --mode legacy|native   build with the project's own build files, or natively from anpcx.toml
  --provider <name>      package manager (see `anpcx support`), or none: leave them to the build
  --system <name>        build system (see `anpcx support`)
  --generator <name>     CMake generator
  -D<VAR=value>          pass a definition to CMake
  -j <n>                 parallel jobs
  --with <pkg[@version]> dependency for single-file run
  --resolution <mode>    how versions are made to fit: compatible (default), newest or exact
  --locked               fail instead of changing anpcx.lock
  --offline              install packages from the local caches only
  --refresh              run the package manager even when nothing changed
  --no-sync              add, remove: only edit anpcx.toml
  --frozen               --locked and --offline
  --compiler-cache NAME  choose an installed compiler cache
  --no-cache             do not add a compiler cache
  --dry-run              clean, cache clean: say what would be removed and remove nothing
  --wait                 cache clean: wait for builds in progress instead of leaving the cache
  --json                 one JSON document, errors included (build, inspect, profile, doctor, plan, support, tree,
                         why --..., sync, lock, update, clean, cache stats/clean, version, bench, optimize, toolchain list)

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

		// "[a, b]" lines for the keys the default layout does not cover.
		std::string LayoutSettings(const SourceLayout& layout)
		{
			const auto line = [&](const std::string_view key, const std::vector<std::string>& paths, const std::string_view usual) {
				const auto isUsual = std::ranges::all_of(paths, [&](const std::string& path) {
					return (path == usual) || ((key == "sources") && !layout.isSrcPartial && path.starts_with("src/"));
				});
				if (isUsual)
				{
					return std::string{};
				}
				auto text = std::string{ key } + " = [";
				// A JSON string is also a TOML string.
				for (const auto& path : paths) { text += "\n\t" + Json(path).dump() + ","; }
				return text + "\n]\n";
			};
			// With another directory listed, include/ has to be listed too.
			return line("sources", layout.sources, "src") + line("include", layout.include, "include");
		}

		// Adopted as it is: the project's own files keep building it, and nothing of theirs changes.
		Result<int> Adopt(const fs::path& directory, const std::string& name, const std::string& package)
		{
			const auto around = FindProject(DefaultComponents(), directory);
			if (around && (around->root != fs::weakly_canonical(directory)) && (around->root != directory))
			{
				return Fail("this is part of the project in " + around->root.string() + "; run `anpcx init` there");
			}
			ANPCX_CHECK(WriteFile(
			    directory / "anpcx.toml",
			    "[project]\nname = \"" + name + "\"\nmode = \"legacy\"\n" + (package.empty() ? "" : "\n" + package)));
			std::println("created {}; the project's own build files still build it", (directory / "anpcx.toml").string());
			return 0;
		}

		// The name of a directory, with what a project name cannot hold replaced.
		std::string NameOf(const fs::path& directory)
		{
			auto name = directory.filename().string();
			for (auto& c : name) { c = IsValidName(std::string{ 'a', c }) ? c : '-'; }
			return IsValidName(name) ? name : "project";
		}

		Result<int> Init(const Options& options, CliCommand /*command*/)
		{
			const auto operands = Operands(options);
			const auto current = fs::current_path();
			const auto isHereNamed = operands.empty() || (operands.front() == ".");
			const auto directory = isHereNamed ? current : current / operands.front();
			const auto name = isHereNamed ? NameOf(current) : operands.front();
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
			if (fs::exists(directory / "anpcx.toml"))
			{
				return Fail("anpcx.toml already exists; `anpcx build` works as it is");
			}
			const auto isHere = [&](const std::string_view file) { return HasFile(directory, file); };
			const auto hasBuild = std::ranges::any_of(DefaultComponents().systems, [&](const SystemEntry& system) {
				return std::ranges::any_of(system.descriptor.markers, isHere);
			});
			if (hasBuild)
			{
				return Adopt(directory, name, package);
			}
			if (const auto* const found = std::ranges::find_if(UnsupportedBuildFiles, isHere);
			    found != UnsupportedBuildFiles.end())
			{
				return Fail(std::string{ *found } + " builds this project, and anpcx cannot drive it yet", ErrorKind::NotImplemented);
			}
			SourceLayout layout;
			if (fs::is_directory(directory))
			{
				ANPCX_TRY(found, ScanSources(directory));
				layout = std::move(found);
			}
			if (layout.mains.size() > 1)
			{
				std::string files;
				for (const auto& file : layout.mains) { files += "\n  " + file; }
				return Fail("anpcx.toml builds one program, but these files each define main():" + files);
			}
			ANPCX_CHECK(WriteFile(
			    directory / "anpcx.toml",
			    "[project]\nname = \"" + name + "\"\nversion = \"0.1.0\"\nstandard = 23\n" + LayoutSettings(layout) +
			        "\n" + package + "[dependencies]\n"));
			if (layout.sources.empty())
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
				std::println("{}", Document(Json::parse(text)));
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
				std::println("{}", Document({ { "tools", tools } }));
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
					continue;
				}
				ANPCX_TRY(code, RunProgram(*program, { std::string{ cache.reportArgument } }));
				if (code != 0)
				{
					return code;
				}
			}
			return 0;
		}

		Result<int> CacheStatsDocument()
		{
			Json totals = Json::object();
			for (const auto& cache : DefaultComponents().caches)
			{
				const auto program = Which(cache.descriptor.executables.front());
				if (!program || cache.jsonArguments.empty())
				{
					continue;
				}
				std::vector<std::string> arguments{ program->string() };
				arguments.insert(arguments.end(), cache.jsonArguments.begin(), cache.jsonArguments.end());
				std::string output;
				ANPCX_TRY(code, Run({ .arguments = arguments, .capture = &output }));
				auto data = Json::parse(output, nullptr, false);
				if ((code != 0) || !data.is_object())
				{
					return Fail(program->string() + " did not report JSON statistics");
				}
				if (!cache.countersKey.empty() && !data.contains(cache.countersKey))
				{
					return Fail(program->string() + " did not report cache counters");
				}
				totals[cache.descriptor.id.value] = cache.countersKey.empty() ? data : data.at(cache.countersKey);
			}
			std::println("{}", Document({ { "cache", CacheRoot().string() }, { "bytes", CacheBytes() }, { "tools", totals } }));
			return 0;
		}

		Result<int> CleanCache(const Options& options)
		{
			const auto isJson = options.format == OutputFormat::Json;
			if (options.isDryRun)
			{
				if (isJson)
				{
					std::println("{}", Document({ { "cache", CacheRoot().string() }, { "dryRun", true }, { "bytes", CacheBytes() } }));
				}
				else
				{
					std::println(
					    "would clear {} ({:.1f} MiB); running programs keep theirs", CacheRoot().string(),
					    static_cast<double>(CacheBytes()) / BytesPerMib);
				}
				return 0;
			}
			ANPCX_TRY(cleared, ClearCache(options.isWaiting));
			const auto kept = cleared.value_or(0);
			if (isJson)
			{
				std::println("{}", Document({ { "cache", CacheRoot().string() }, { "dryRun", false }, { "kept", kept }, { "busy", !cleared } }));
				return 0;
			}
			if (!cleared)
			{
				std::println("nothing removed: builds are using the cache; `anpcx cache clean --wait` waits for them");
				return 0;
			}
			if (kept > 0)
			{
				std::println("kept {} in use by a running program; clean again when it has ended", kept);
			}
			std::println("cleared {} (the caches of the tools themselves are left to them)", CacheRoot().string());
			return 0;
		}

		Result<int> Cache(const Options& options, CliCommand /*command*/)
		{
			const auto operands = Operands(options);
			if (operands == std::vector<std::string>{ "stats" })
			{
				if (options.format == OutputFormat::Json)
				{
					return CacheStatsDocument();
				}
				return CacheStats();
			}
			if (operands != std::vector<std::string>{ "clean" })
			{
				return Fail("usage: anpcx cache stats|clean", ErrorKind::Usage);
			}
			return CleanCache(options);
		}

		// Found once: the toolchain selection has often asked already.
		Result<Project> InvocationProject(const Options& options)
		{
			return options.project ? *options.project :
			                         FindProject(DefaultComponents(), fs::current_path(), options.build.mode);
		}

		Result<int> EditDependencies(const Options& options, const CliCommand command)
		{
			const auto isAdding = command == CliCommand::Add;
			const auto operands = Operands(options);
			if (operands.empty())
			{
				return Fail("usage: anpcx " + options.words.front() + " <package>...", ErrorKind::Usage);
			}
			ANPCX_TRY(project, InvocationProject(options));
			if (project.dependencies != DependencyOwner::Anpcx)
			{
				return Fail("this project declares dependencies itself; edit its own manifest instead");
			}
			const auto edit = [&](const std::string& before) -> Result<std::string> {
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
				return text;
			};
			ANPCX_CHECK(EditProject(DefaultComponents(), project, options.build, options.sync, edit));
			const auto file = (project.root / "anpcx.toml").string();
			std::println("updated {}{}", file, (options.sync == SyncPolicy::None) ? "; run `anpcx sync` or `anpcx build`" : "");
			return 0;
		}

		void PrintNotes(const std::vector<std::string>& notes)
		{
			for (const auto& note : notes) { std::println(stderr, "anpcx: {}", note); }
		}

		Result<Project> CurrentProject(const Options& options)
		{
			ANPCX_TRY(project, InvocationProject(options));
			if (project.root != fs::current_path())
			{
				std::println(stderr, "anpcx: project {}", project.root.string());
			}
			return project;
		}

		void PrintSynced(const std::optional<Synchronized>& synchronized, const OutputFormat format)
		{
			if (format == OutputFormat::Json)
			{
				Json document{ { "dependencies", nullptr }, { "buildType", nullptr } };
				if (synchronized)
				{
					document = { { "dependencies", synchronized->dependencies }, { "buildType", ToString(synchronized->buildType) } };
				}
				std::println("{}", Document(std::move(document)));
			}
			else if (synchronized)
			{
				const auto type = ToString(synchronized->buildType);
				std::println("synced {} direct dependencies{}", synchronized->dependencies, type.empty() ? "" : std::format(" ({})", type));
			}
			else
			{
				std::println("no dependencies managed by anpcx");
			}
		}

		void PrintLocked(const std::optional<fs::path>& lockfile, const OutputFormat format)
		{
			if (format == OutputFormat::Json)
			{
				std::println("{}", Document({ { "lockfile", lockfile ? Json(lockfile->string()) : Json(nullptr) } }));
			}
			else if (lockfile)
			{
				std::println("versions are locked in {}", lockfile->string());
			}
			else
			{
				std::println("no dependencies managed by anpcx");
			}
		}

		// `sync`, `lock` and `update`.
		Result<int> Dependency(const Options& options, const CliCommand command)
		{
			ANPCX_TRY(project, CurrentProject(options));
			if (command == CliCommand::Sync)
			{
				ANPCX_TRY(synchronized, SynchronizeProject(DefaultComponents(), project, options.build, PrintNotes));
				PrintSynced(synchronized, options.format);
			}
			else
			{
				ANPCX_TRY(lockfile, LockProject(DefaultComponents(), project, options.build, (command == CliCommand::Lock) ? PinPolicy::Keep : PinPolicy::Resolve, PrintNotes));
				PrintLocked(lockfile, options.format);
			}
			return 0;
		}

		// `why --provider`, `--rebuild`, ...: the planner's records, and for a rebuild what the build system says.
		Result<int> ExplainDecisions(const Options& options)
		{
			ANPCX_TRY(project, CurrentProject(options));
			const auto& components = DefaultComponents();
			auto build = options.build;
			// The compiler too is only known from the build directory.
			build.isExplainOnly = (options.topic == "rebuild") || (options.topic == "compiler");
			build.toolOutput = OutputRouting::Stderr;
			build.isExplaining = true;
			ANPCX_TRY(plan, MakePlan(components, project, build));
			auto compiler = GetEnvironment("CXX");
			std::string reason{ "the build system's default" };
			if (!options.toolchainNote.empty())
			{
				reason = options.toolchainNote;
			}
			else if (!compiler.empty())
			{
				reason = "CXX is set in the environment";
			}
			std::vector<std::string> reasons;
			if (build.isExplainOnly)
			{
				ANPCX_TRY(report, Execute(components, plan));
				reasons = (options.topic == "rebuild") ? report.reasons : std::vector<std::string>{};
				if (!report.compiler.empty())
				{
					compiler = report.compiler;
					reason += "; the configured build directory records it";
				}
			}
			plan.decisions.push_back(
			    { .subject = "compiler", .value = compiler.empty() ? "chosen by the build system" : compiler, .reason = reason });
			constexpr std::array Subjects{
				std::pair{ "provider", "provider" },        std::pair{ "system", "build system" },
				std::pair{ "generator", "generator" },      std::pair{ "compiler", "compiler" },
				std::pair{ "configuration", "build type" }, std::pair{ "cache", "compiler cache" }
			};
			const auto* const wanted = std::ranges::find(Subjects, options.topic, [](const auto& entry) {
				return std::string_view{ entry.first };
			});
			auto list = Json::array();
			for (const auto& [subject, value, why] : plan.decisions)
			{
				if ((wanted == Subjects.end()) || (subject == wanted->second))
				{
					list.push_back({ { "subject", subject }, { "value", value }, { "reason", why } });
				}
			}
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", Document({ { "decisions", list }, { "rebuild", reasons } }));
				return 0;
			}
			for (const auto& entry : list)
			{
				std::println(
				    "{}: {}\n    {}", entry.at("subject").get<std::string>(), entry.at("value").get<std::string>(),
				    entry.at("reason").get<std::string>());
			}
			for (const auto& line : reasons) { std::println("{}", line); }
			return 0;
		}

		// `tree` and `why`.
		Result<int> ShowDependencies(const Options& options, const CliCommand command)
		{
			const auto operands = Operands(options);
			auto view = options.tree;
			if (command == CliCommand::Why)
			{
				if (operands.empty() && (!options.topic.empty() || (options.format == OutputFormat::Json)))
				{
					return ExplainDecisions(options);
				}
				if ((operands.size() != 1) || !options.topic.empty() || view.depth || view.isInverted ||
				    !view.package.empty() || (options.format == OutputFormat::Json))
				{
					return Fail("usage: anpcx why <package> | --provider|--system|--generator|--compiler|--configuration|--cache|--rebuild [--json]", ErrorKind::Usage);
				}
				view = { .package = operands.front(), .isInverted = true };
			}
			else if (!operands.empty())
			{
				return Fail("usage: anpcx tree [--depth <n>] [--invert] [--package <name>] [--json]", ErrorKind::Usage);
			}
			else if ((options.format == OutputFormat::Json) && (view.depth || view.isInverted || !view.package.empty()))
			{
				return Fail("--json prints the whole graph; leave out --depth, --invert and --package", ErrorKind::Usage);
			}
			ANPCX_TRY(project, CurrentProject(options));
			ANPCX_TRY(found, GraphDependencies(DefaultComponents(), project, options.build));
			if (!found && (options.format == OutputFormat::Json))
			{
				std::println("{}", Document({ { "nodes", Json::array() } }));
				return 0;
			}
			if (!found)
			{
				std::println("no dependencies managed by anpcx");
				return 0;
			}
			auto& graph = found->graph;
			graph.nodes.front().name = project.root.filename().string();
			graph.nodes.front().version.clear();
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", ToJson(graph));
				return 0;
			}
			ANPCX_TRY(text, RenderTree(graph, view));
			std::print("{}", text);
			if (command == CliCommand::Why)
			{
				auto lockfile = "anpcx." + options.build.components.provider + ".lock";
				lockfile = fs::exists(project.root / lockfile) ? lockfile : "anpcx.lock";
				const auto with = fs::exists(project.root / lockfile) ? " with " + lockfile : std::string{};
				std::println("resolved by {}{}", found->provider, with);
			}
			return 0;
		}

		// The build directories `clean` is about: every environment's, or only the current one's.
		Result<std::vector<fs::path>> CleanTargets(const Options& options, const Project& project, const fs::path& builds)
		{
			if (options.isEverything)
			{
				return std::vector{ builds };
			}
			// Only the directories of the environment a build would use now; no tool is needed to tell.
			ANPCX_TRY(plan, Resolve(DefaultComponents(), project, options.build));
			std::vector<fs::path> found;
			std::error_code error;
			for (fs::directory_iterator it{ builds, error }, end; !error && (it != end); it.increment(error))
			{
				const auto record = ReadFile(it->path() / EnvironmentRecord);
				if (record ? (*record == plan.options.identity) : plan.options.environment.empty())
				{
					found.push_back(it->path());
				}
			}
			return found;
		}

		// Removes, or for a preview only names, those of the directories that are there.
		Result<Json> Remove(const std::vector<fs::path>& directories, const Options& options)
		{
			auto removed = Json::array();
			std::error_code error;
			for (const auto& directory : directories)
			{
				if (!fs::exists(directory, error))
				{
					continue;
				}
				if (!options.isDryRun)
				{
					fs::remove_all(directory, error);
					if (error)
					{
						return Fail("cannot clean: " + error.message());
					}
				}
				removed.push_back(directory.string());
				if (options.format != OutputFormat::Json)
				{
					std::println("{} {}", options.isDryRun ? "would remove" : "removed", directory.string());
				}
			}
			return removed;
		}

		Result<int> Clean(const Options& options, CliCommand /*command*/)
		{
			if (!options.build.buildDirectory.empty())
			{
				return Fail("anpcx never deletes a --build-dir; remove it yourself", ErrorKind::Usage);
			}
			ANPCX_TRY(project, CurrentProject(options));
			std::optional<FileLock> lock;
			if (!options.isDryRun) // a preview writes nothing, not even the lock file
			{
				ANPCX_CHECK(PrepareState(project));
				ANPCX_TRY(own, FileLock::Acquire(project.state / "lock")); // waits for a running build
				lock = std::move(own);
			}
			const auto builds = project.state / "build";
			ANPCX_TRY(targets, CleanTargets(options, project, builds));
			ANPCX_TRY(removed, Remove(targets, options));
			if (!options.isDryRun)
			{
				std::error_code error;
				fs::remove(builds, error); // only when nothing is left in it
			}
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", Document({ { "removed", removed }, { "dryRun", options.isDryRun } }));
			}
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
			const auto operands = Operands(options);
			const std::vector<fs::path> others{ operands.begin() + 1, operands.end() };
			ANPCX_TRY(report, BuildFile(DefaultComponents(), operands.front(), options.packages, build, others));
			PrintNotes(report.notes);
			return RunProgram(report.executable, options.passthrough);
		}


		// What a build would do. Reads only.
		Result<int> ShowPlan(const Options& options, CliCommand /*command*/)
		{
			ANPCX_TRY(project, CurrentProject(options));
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
				std::println("{}", Document(std::move(report)));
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

		// Refused before anything is installed or built.
		Result<> CheckSystemServes(const SystemEntry& system, const CliCommand command, const Options& options)
		{
			if ((command == CliCommand::Test) && (system.test == nullptr))
			{
				return Fail(std::string{ system.descriptor.name } + " tests are not implemented", ErrorKind::NotImplemented);
			}
			if (command == CliCommand::Install)
			{
				if (options.prefix.empty())
				{
					return Fail("usage: anpcx install --prefix <dir>", ErrorKind::Usage);
				}
				if (system.install == nullptr)
				{
					return Fail("`anpcx install` is not implemented for " + std::string{ system.descriptor.name } + " projects", ErrorKind::NotImplemented);
				}
			}
			if ((command == CliCommand::Run) && (system.findExecutable == nullptr))
			{
				return Fail("`anpcx run` is not implemented for " + std::string{ system.descriptor.name } + " projects", ErrorKind::NotImplemented);
			}
			return {};
		}

		Result<int> BuildProject(const Options& options, const CliCommand command)
		{
			if ((command == CliCommand::Profile) && (Operands(options) != std::vector<std::string>{ "build" }))
			{
				return Fail("usage: anpcx profile build", ErrorKind::Usage);
			}
			ANPCX_TRY(project, CurrentProject(options));
			const auto hasTest = [](const Manifest& manifest) {
				return std::ranges::any_of(manifest.targets, &Target::isTest);
			};
			if ((command == CliCommand::Test) && project.IsGenerated() && !hasTest(project.manifest.value_or(Manifest{})))
			{
				return Fail("anpcx.toml has no test; set test = true on an executable target", ErrorKind::NotImplemented);
			}
			const auto& components = DefaultComponents();
			ANPCX_TRY(plan, MakePlan(components, project, options.build));
			ANPCX_CHECK(CheckSystemServes(*plan.system, command, options));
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
			if (command == CliCommand::Install)
			{
				ANPCX_CHECK(plan.system->install(report, options.prefix));
				return 0;
			}
			if (command == CliCommand::Run)
			{
				ANPCX_TRY(program, plan.system->findExecutable(report, plan.options.target));
				return RunProgram(program, options.passthrough);
			}
			return 0;
		}

		// The database of the build made last, which is in a directory the tool would not look into.
		fs::path CompileDatabase(const Project& project)
		{
			fs::path newest;
			std::error_code error;
			for (fs::directory_iterator it{ project.state / "build", error }, end; !error && (it != end); it.increment(error))
			{
				const auto file = it->path() / "compile_commands.json";
				std::error_code missing;
				if (fs::exists(file, missing) && (newest.empty() || (fs::last_write_time(file) > fs::last_write_time(newest))))
				{
					newest = file;
				}
			}
			return newest;
		}

		// What the user says about the database, or about the files of a tool that reads them from it, stands.
		std::optional<std::string>
		DatabaseArgument(const ToolEntry& tool, const Project& project, const std::vector<std::string>& given)
		{
			const auto isProject = tool.database == "--project=";
			const auto isDecided = std::ranges::any_of(given, [&](const std::string& argument) {
				return argument.starts_with("-p") || argument.starts_with("--compile-commands-dir") ||
				    argument.starts_with("--project") || (isProject && !argument.starts_with('-'));
			});
			const auto file = CompileDatabase(project);
			if (isDecided || file.empty())
			{
				return std::nullopt;
			}
			return std::string{ tool.database } + (isProject ? file : file.parent_path()).string();
		}

		// Whether the user already said what to debug, or asked for something that needs no program.
		bool NamesProgram(const std::vector<std::string>& given)
		{
			constexpr std::array<std::string_view, 8> Says{ "--", "--args", "-p",        "--pid",
				                                            "-c", "--core", "--version", "--help" };
			return std::ranges::any_of(given, [&](const std::string& argument) {
				std::error_code error;
				return std::ranges::contains(Says, argument) || fs::is_regular_file(argument, error);
			});
		}

		// What `run` would start, built first as `run` builds it.
		Result<fs::path> ProgramToDebug(const Components& components, const Project& project, const Options& options)
		{
			auto build = options.build;
			build.toolOutput = OutputRouting::Stderr;
			ANPCX_TRY(plan, MakePlan(components, project, build));
			ANPCX_CHECK(CheckSystemServes(*plan.system, CliCommand::Run, options));
			PrintNotes(plan.notes);
			ANPCX_TRY(report, Execute(components, plan));
			PrintNotes(report.notes);
			return plan.system->findExecutable(report, plan.options.target);
		}

		// The program, what the user passed, and what a tool needs to find the project's build.
		Result<std::vector<std::string>>
		ToolCommand(const Components& components, const std::string_view name, const fs::path& program, const Project* const project, const Options& options)
		{
			std::vector<std::string> command{ program.string() };
			const auto* const entry = FindById(components.tools, name);
			if ((entry != nullptr) && !entry->database.empty() && (project != nullptr))
			{
				if (const auto database = DatabaseArgument(*entry, *project, options.passthrough))
				{
					command.push_back(*database);
				}
			}
			command.insert(command.end(), options.passthrough.begin(), options.passthrough.end());
			if ((entry != nullptr) && !entry->program.empty() && (project != nullptr) && !NamesProgram(options.passthrough))
			{
				ANPCX_TRY(debugged, ProgramToDebug(components, *project, options));
				command.emplace_back(entry->program);
				command.push_back(debugged.string());
			}
			return command;
		}

		// `anpcx <component> ...` is that tool's own command, with what anpcx.toml says about running it.
		Result<int> RunTool(const std::string_view name, const Options& options)
		{
			const auto& components = DefaultComponents();
			const auto tool = FindTool(components, name);
			if (!tool)
			{
				return Fail(
				    { .message = "unknown command " + std::string{ name } + " (see `anpcx --help`)",
				      .kind = ErrorKind::Usage,
				      .code = "unknown-command",
				      .suggestion = { "anpcx", "--help" } });
			}
			// The tool also runs outside a project; a broken anpcx.toml is still reported.
			const auto project = FindProject(components, fs::current_path(), options.build.mode);
			if (!project && fs::exists(fs::current_path() / "anpcx.toml"))
			{
				return std::unexpected{ project.error() };
			}
			const auto manifest = project ? project->manifest.value_or(Manifest{}) : Manifest{};
			const auto table = [](const std::map<std::string, ProviderSettings>& tables, const std::string& key) {
				const auto found = tables.find(key);
				return (found == tables.end()) ? ProviderSettings::object() : found->second;
			};
			std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
			// A provider's tool may need more than its environment, such as a lock.
			if (const auto* const provider = FindById(components.providers, name); (provider != nullptr) && (provider->tool != nullptr))
			{
				ANPCX_TRY(code, provider->tool(table(manifest.providers, std::string{ name }), options.passthrough));
				return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
			}
			const auto program = Which(tool->executable);
			if (!program)
			{
				return Fail({ .message = std::string{ tool->executable } + " is not found on PATH", .code = "tool-not-found" });
			}
			const auto* const found = project ? &*project : nullptr;
			ANPCX_TRY(command, ToolCommand(components, name, *program, found, options));
			const auto* const entry = FindById(components.tools, name);
			// A first argument that is no option is the file the user chose.
			const auto isInRoot = (entry != nullptr) && entry->isRunInRoot && project &&
			    std::ranges::all_of(options.passthrough, [](const std::string& argument) {
				                      return argument.starts_with('-') && (argument != "-g");
			                      });
			const auto variables =
			    table(manifest.tools, std::string{ tool->category } + "." + std::string{ name }).value("env", ProviderSettings::object());
			Environment environment;
			for (const auto& [key, value] : variables.items())
			{
				if (value.is_string())
				{
					environment.emplace(key, value.template get<std::string>());
				}
			}
			ANPCX_TRY(code, Run({ .arguments = command, .environment = environment, .directory = isInRoot ? project->root : fs::path{} }));
			return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
		}

		// Every option the help names, so that completions cannot fall behind it.
		std::string HelpOptions()
		{
			constexpr std::string_view Letters{ "abcdefghijklmnopqrstuvwxyz-" };
			std::set<std::string_view> found;
			for (auto at = Help.find("--"); at != std::string_view::npos; at = Help.find("--", at + 2))
			{
				const auto end = std::min(Help.find_first_not_of(Letters, at), Help.size());
				if ((end - at) > 2)
				{
					found.insert(Help.substr(at, end - at));
				}
			}
			std::string names;
			for (const auto name : found) { names += (names.empty() ? "" : " ") + std::string{ name }; }
			return names;
		}

		Result<int> PrintCompletions(const Options& options, CliCommand /*command*/);

		// A command that needs no other argument than the command line.
		template <Result<int> (*Command)(const Options&)> Result<int> Forward(const Options& options, CliCommand /*command*/)
		{
			return Command(options);
		}

		struct Entry
		{
			std::string_view name;
			CliCommand command;
			Result<int> (*handler)(const Options&, CliCommand);
		};

		constexpr std::array Commands{
			Entry{ .name = "init", .command = CliCommand::Init, .handler = Init },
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
			Entry{ .name = "tree", .command = CliCommand::Tree, .handler = ShowDependencies },
			Entry{ .name = "why", .command = CliCommand::Why, .handler = ShowDependencies },
			Entry{ .name = "bench", .command = CliCommand::Bench, .handler = Forward<BenchCommand> },
			Entry{ .name = "optimize", .command = CliCommand::Optimize, .handler = Forward<OptimizeCommand> },
			Entry{ .name = "toolchain", .command = CliCommand::Toolchain, .handler = Forward<ToolchainCommand> },
			Entry{ .name = "self", .command = CliCommand::Self, .handler = Forward<SelfCommand> },
			Entry{ .name = "clean", .command = CliCommand::Clean, .handler = Clean },
			Entry{ .name = "build", .command = CliCommand::Build, .handler = BuildProject },
			Entry{ .name = "run", .command = CliCommand::Run, .handler = BuildProject },
			Entry{ .name = "test", .command = CliCommand::Test, .handler = BuildProject },
			Entry{ .name = "profile", .command = CliCommand::Profile, .handler = BuildProject },
			Entry{ .name = "install", .command = CliCommand::Install, .handler = BuildProject },
			Entry{ .name = "completions", .command = CliCommand::Completions, .handler = PrintCompletions }
		};

		Result<int> PrintCompletions(const Options& options, CliCommand /*command*/)
		{
			const auto operands = Operands(options);
			const auto shell = (operands.size() == 1) ? operands.front() : std::string{};
			std::string commands{ "help version" };
			for (const auto& entry : Commands) { commands += " " + std::string{ entry.name }; }
			const auto longOptions = HelpOptions();
			if (shell == "bash")
			{
				std::println("complete -o default -W '{} {}' anpcx", commands, longOptions);
			}
			else if (shell == "zsh")
			{
				std::println(
				    "#compdef anpcx\n_anpcx() {{\n\tif (( CURRENT == 2 )); then compadd -- {}\n\telif [[ $PREFIX == -* "
				    "]]; then compadd -- {}\n\telse _files\n\tfi\n}}\ncompdef _anpcx anpcx",
				    commands, longOptions);
			}
			else if (shell == "fish")
			{
				std::println("complete -c anpcx -n __fish_use_subcommand -a '{}'", commands);
				std::istringstream words{ longOptions };
				for (std::string word; words >> word;) { std::println("complete -c anpcx -l {}", word.substr(2)); }
			}
			else if (shell == "powershell")
			{
				std::println(
				    "Register-ArgumentCompleter -Native -CommandName anpcx -ScriptBlock {{\n\tparam($word)\n\t('{} {}' "
				    "-split ' ') | Where-Object {{ $_ -like \"$word*\" }}\n}}",
				    commands, longOptions);
			}
			else
			{
				return Fail("usage: anpcx completions bash|zsh|fish|powershell", ErrorKind::Usage);
			}
			return 0;
		}
	}

	namespace
	{
		// Puts the installed tools on PATH, after the system's own, and returns the lease that keeps them there.
		std::optional<FileLock> UseManagedTools(const std::string_view name)
		{
			// These start no tool.
			constexpr std::array<std::string_view, 4> Toolless{ "clean", "completions", "init", "support" };
			std::optional<FileLock> lease;
			if (std::ranges::contains(Toolless, name))
			{
				return lease;
			}
			// None for `toolchain`: `toolchain remove` would wait for itself.
			if (name != "toolchain")
			{
				lease = HoldTools();
			}
			auto path = GetEnvironment("PATH");
			const auto length = path.size();
			for (const auto& directory : ManagedProgramDirectories())
			{
				path += PathListSeparator + directory.string();
			}
			if (path.size() != length)
			{
				SetEnvironment("PATH", path);
			}
			return lease;
		}
	}

	namespace
	{
		// The commands that have to know which compiler and environment a build would use.
		constexpr std::array<std::string_view, 18> Planning{ "add", "bench", "build",    "install", "clean",   "lock",
			                                                 "gdb", "lldb",  "optimize", "plan",    "profile", "remove",
			                                                 "run", "sync",  "test",     "tree",    "update",  "why" };

		// The compiler [environments.<name>] sets, when anpcx.toml has that environment.
		std::string EnvironmentCompiler(const Result<Project>& project, const std::string& name)
		{
			if (!project || !project->manifest)
			{
				return {};
			}
			const auto& all = project->manifest->environments;
			const auto found = all.find(name.empty() ? std::string{ DefaultEnvironment } : name);
			return (found == all.end()) ? std::string{} : found->second.compiler;
		}

		// `--dry-run` and `--json` promise something only some commands can keep.
		Result<> CheckOutputOptions(const Options& options, const std::string& name)
		{
			const auto isCacheClean = (name == "cache") && (options.words.size() == 2) && (options.words.back() == "clean");
			if (options.isDryRun && (name != "clean") && !isCacheClean)
			{
				return Fail("--dry-run applies to clean and cache clean; `anpcx plan` previews a build", ErrorKind::Usage);
			}
			constexpr std::array<std::string_view, 14> Documents{ "bench", "build",    "clean",  "doctor",  "inspect",
				                                                  "lock",  "optimize", "plan",   "profile", "support",
				                                                  "sync",  "tree",     "update", "why" };
			const auto isListing = (name == "toolchain") && (options.words.size() == 2) && (options.words.back() == "list");
			// An unknown name is reported as that, not as this.
			// `help` and a component's own command have no document either.
			const auto isKnown = (name == "help") || std::ranges::contains(Commands, name, &Entry::name) ||
			    FindTool(DefaultComponents(), name).has_value();
			if ((options.format == OutputFormat::Json) && isKnown && !std::ranges::contains(Documents, name) &&
			    !isListing && !isCacheClean && (options.words != std::vector<std::string>{ "cache", "stats" }))
			{
				return Fail("--json is not available for this command", ErrorKind::Usage);
			}
			return {};
		}

		// Options that exactly one command takes.
		Result<> CheckCommandOptions(const Options& options, const std::string& name)
		{
			if (!options.build.triple.empty() && ((name != "run") || (options.words.size() < 2)))
			{
				return Fail("--target-triple applies to `anpcx run <file>`", ErrorKind::Usage);
			}
			if (!options.prefix.empty() && (name != "install"))
			{
				return Fail("--prefix only applies to `anpcx install`", ErrorKind::Usage);
			}
			if (options.isWaiting && ((name != "cache") || (options.words.size() != 2) || (options.words.back() != "clean")))
			{
				return Fail("--wait only applies to `anpcx cache clean`", ErrorKind::Usage);
			}
			if (options.isEverything && (name != "clean"))
			{
				return Fail("--all only applies to `anpcx clean`", ErrorKind::Usage);
			}
			return {};
		}

		// An option of one command must not be silently ignored by another.
		Result<> CheckOptionOwners(const Options& options, const std::string& name)
		{
			const auto hasTreeOption = options.tree.depth || options.tree.isInverted || !options.tree.package.empty();
			if (hasTreeOption && (name != "tree") && (name != "why"))
			{
				return Fail("--depth, --invert and --package only apply to `anpcx tree`", ErrorKind::Usage);
			}
			const auto hasBenchOption = options.runs || options.warmup || !options.scenario.empty() ||
			    !options.save.empty() || !options.baseline.empty();
			const auto hasEnvironmentOption = !options.build.environmentName.empty() || !options.build.compiler.empty();
			if (hasEnvironmentOption && !std::ranges::contains(Planning, name))
			{
				return Fail("--env and --compiler do not apply to " + name, ErrorKind::Usage);
			}
			if (!options.build.environmentName.empty() && (name == "run") && (options.words.size() > 1))
			{
				return Fail("--env applies to commands on a project", ErrorKind::Usage);
			}
			const auto isWithoutProject = (name == "support") || (name == "version") || (name == "init") ||
			    ((name == "run") && (options.words.size() > 1));
			if ((options.build.mode != BuildOwner::Unspecified) && isWithoutProject)
			{
				return Fail("--mode applies to commands on a project", ErrorKind::Usage);
			}
			ANPCX_CHECK(CheckOutputOptions(options, name));
			ANPCX_CHECK(CheckCommandOptions(options, name));
			if ((hasBenchOption && (name != "bench")) || (options.isBuildWanted && (name != "optimize")) ||
			    (options.isGlobal && (name != "toolchain")))
			{
				return Fail("an option of bench, optimize or toolchain does not apply to " + name, ErrorKind::Usage);
			}
			return {};
		}

		Result<int> PrintHelp(const OutputFormat format)
		{
			if (format == OutputFormat::Json)
			{
				return Fail("--json is not available for this command", ErrorKind::Usage);
			}
			std::print("{}", Help);
			std::string names;
			for (const auto& tool : Tools(DefaultComponents())) { names.append(" ").append(tool.id); }
			std::println("\n<name> is one of:{}", names);
			return 0;
		}
	}

	namespace
	{
		void PrintVersion(const OutputFormat format)
		{
			if (format == OutputFormat::Json)
			{
				std::println("{}", Document({ { "version", ANPCX_VERSION } }));
			}
			else
			{
				std::println("anpcx {}", ANPCX_VERSION);
			}
		}
	}

	Result<int> RunCommand(Options options)
	{
		if (options.words.empty() || (options.words.front() == "help"))
		{
			return PrintHelp(options.format);
		}
		const auto name = options.words.front();
		if (name == "version")
		{
			PrintVersion(options.format);
			return 0;
		}
		const auto isRunningFile = (name == "run") && (options.words.size() > 1);
		if (!options.packages.empty() && !isRunningFile)
		{
			return Fail("--with only applies to `anpcx run <file>`", ErrorKind::Usage);
		}
		ANPCX_CHECK(CheckOptionOwners(options, name));
		// Only the result goes to stdout, not what the package manager says on the way.
		if ((options.format == OutputFormat::Json) || (name == "run") || (name == "tree") || (name == "why") ||
		    (name == "bench") || (name == "optimize"))
		{
			options.build.toolOutput = OutputRouting::Stderr;
		}
		const auto tools = UseManagedTools(name);
		// `clean --all` removes every environment, so it needs none of them.
		if (std::ranges::contains(Planning, name) && !((name == "clean") && options.isEverything))
		{
			options.project = FindProject(DefaultComponents(), fs::current_path(), options.build.mode);
			const auto& found = *options.project;
			// A compiler named on the command line, by itself or through --env, beats CC and CXX.
			const auto& named = options.build.environmentName;
			auto asked = options.build.compiler;
			const auto declared = EnvironmentCompiler(found, named);
			asked = (asked.empty() && !named.empty()) ? declared : asked;
			ANPCX_TRY(selected, ApplySelectedToolchain(DefaultComponents(), found ? found->root : fs::current_path(), asked, declared));
			if (!selected.empty())
			{
				std::println(stderr, "anpcx: {}", selected);
				options.toolchainNote = selected;
			}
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
		return RunTool(name, options);
	}
}
