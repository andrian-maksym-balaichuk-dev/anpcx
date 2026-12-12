#include <cli/Commands.h>
#include <cli/Report.h>

#include <build/backends/cmake/Build.h>
#include <build/backends/direct/Script.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <nlohmann/json.hpp>

#include <array>
#include <cstdio>
#include <print>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr double BytesPerMib{ 1048576.0 };

		constexpr std::string_view Help{ R"(anpcx - fast, zero-migration driver for C and C++ builds

usage: anpcx <command> [options]

  init [name]            create a new project (anpcx.toml, src/main.cpp)
  inspect                describe the project without running anything
  add <pkg[@version]>    add a dependency to anpcx.toml     (anpcx projects)
  remove <pkg>           remove a dependency             (anpcx projects)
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
  --provider <name>      conan or vcpkg
  --system <name>        cmake or meson
  --generator <name>     CMake generator
  -D<VAR=value>          pass a definition to CMake
  -j <n>                 parallel jobs
  --with <pkg[@version]> dependency for single-file run
  --locked               fail instead of changing anpcx.lock
  --offline              do not contact Conan remotes
  --refresh              run Conan even when nothing changed
  --frozen               --locked and --offline
  --no-cache             do not add a compiler cache
  --json                 machine-readable output (build, inspect, profile, doctor)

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

		Result<int> Init(const Options& options)
		{
			const auto operands = Operands(options);
			const auto current = fs::current_path();
			const auto directory = operands.empty() ? current : current / operands.front();
			const auto name = operands.empty() ? current.filename().string() : operands.front();
			if (!IsValidName(name))
			{
				return Fail("'" + name + "' is not a valid project name; use `anpcx init <name>`", ErrorKind::Usage);
			}
			for (const auto* const file : { "anpcx.toml", "CMakeLists.txt" })
			{
				if (fs::exists(directory / file))
				{
					return Fail(std::string{ file } + " already exists; `anpcx build` works as it is");
				}
			}
			ANPCX_CHECK(WriteFile(directory / "anpcx.toml", "[project]\nname = \"" + name + "\"\nversion = \"0.1.0\"\nstandard = 23\n\n[dependencies]\n"));
			if (!fs::exists(directory / "src/main.cpp"))
			{
				ANPCX_CHECK(WriteFile(directory / "src/main.cpp", "#include <cstdio>\n\nint main()\n{\n\tstd::puts(\"Hello from " + name + "\");\n}\n"));
			}
			std::println("created {}", (directory / "anpcx.toml").string());
			return 0;
		}

		Result<int> Inspect(const Options& options)
		{
			const auto text = InspectJson(fs::current_path());
			if (options.isJson)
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

		Result<int> Doctor(const Options& options)
		{
			const auto compiler = GetEnvironment("CXX").empty() ? std::string{ "c++" } : GetEnvironment("CXX");
			Json tools = Json::object();
			for (const std::string& tool : std::array<std::string, 6>{ "cmake", "ninja", compiler, "ccache", "sccache", "conan" })
			{
				tools[tool] = DescribeTool(tool);
			}
			if (options.isJson)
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
			const auto isUsable = !tools.at("cmake").is_null() && !tools.at(compiler).is_null();
			return isUsable ? 0 : static_cast<int>(ErrorKind::Environment);
		}

		Result<int> ShowEnvironment(const Options& /*options*/)
		{
			std::println("ANPCX_CACHE_DIR={}", CacheRoot().string());
			for (const auto* const name : { "CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS", "CMAKE_GENERATOR", "CONAN_HOME" })
			{
				std::println("{}={}", name, GetEnvironment(name));
			}
			return 0;
		}

		std::uintmax_t DirectoryBytes(const fs::path& directory)
		{
			std::uintmax_t bytes{ 0 };
			std::error_code error;
			for (fs::recursive_directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->is_regular_file(error) && !it->is_symlink(error))
				{
					bytes += it->file_size(error);
				}
			}
			return bytes;
		}

		Result<int> CacheStats()
		{
			std::println("anpcx cache: {} ({:.1f} MiB)", CacheRoot().string(), static_cast<double>(DirectoryBytes(CacheRoot())) / BytesPerMib);
			const auto ccache = Which("ccache");
			if (!ccache)
			{
				std::println("ccache: not installed");
				return 0;
			}
			return RunProgram(*ccache, { "--show-stats" });
		}

		Result<int> Cache(const Options& options)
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
			ANPCX_TRY(inUse, FileLock::Acquire(CacheUseLock()));
			static_cast<void>(inUse); // held to the end of the scope
			std::error_code error;
			for (const auto* const sub : { "scripts", "envs", "projects" })
			{
				fs::remove_all(CacheRoot() / sub, error);
			}
			std::println("cleared {} (ccache and Conan caches are left to their own tools)", CacheRoot().string());
			return 0;
		}

		Result<int> EditDependencies(const Options& options)
		{
			const auto& command = options.words.front();
			const auto isAdding = command == "add";
			const auto operands = Operands(options);
			if (operands.empty())
			{
				return Fail("usage: anpcx " + command + " <package>...", ErrorKind::Usage);
			}
			ANPCX_TRY(project, FindProject(fs::current_path()));
			if (!project.IsGenerated())
			{
				return Fail("this project declares dependencies itself (conanfile.txt/py); edit that file instead");
			}
			// Reading and rewriting under one lock, or parallel edits lose each other's packages.
			ANPCX_CHECK(PrepareState(project));
			ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
			static_cast<void>(lock); // held to the end of the scope
			auto text = ReadFile(project.root / "anpcx.toml").value_or("");
			for (const auto& spec : operands)
			{
				ANPCX_TRY(package, ParsePackageSpec(spec));
				if (!isAdding && !ParseManifest(text).value_or(Manifest{}).dependencies.contains(package.name))
				{
					return Fail(package.name + " is not a dependency");
				}
				text = EditDependency(text, package.name, isAdding ? std::optional{ package.version } : std::nullopt);
			}
			ANPCX_CHECK(WriteFile(project.root / "anpcx.toml", text));
			std::println("updated {}; run `anpcx sync` or `anpcx build`", (project.root / "anpcx.toml").string());
			return 0;
		}

		Result<Project> CurrentProject()
		{
			const auto current = fs::current_path();
			ANPCX_TRY(project, FindProject(current));
			if (project.root != current)
			{
				std::println(stderr, "anpcx: project {}", project.root.string());
			}
			return project;
		}

		// `sync`, `lock` and `update`.
		Result<int> Dependency(const Options& options)
		{
			const auto& command = options.words.front();
			ANPCX_TRY(project, CurrentProject());
			const auto inUse = FileLock::Acquire(CacheUseLock(), FileLock::Mode::Shared); // best effort
			ANPCX_CHECK(PrepareState(project));
			ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
			static_cast<void>(lock); // held to the end of the scope
			ANPCX_TRY(request, CreateDependencyRequest(project, options.build));
			ANPCX_TRY(isVcpkg, IsVcpkgProject(project, options.build));
			if (isVcpkg && ((command != "sync") || !options.build.provider.empty()))
			{
				return Fail("vcpkg installs during `anpcx build`; `" + command + "` is not implemented for it", ErrorKind::NotImplemented);
			}
			if (request.conanfile.empty())
			{
				std::println("no dependencies managed by anpcx");
				return 0;
			}
			if (command == "sync")
			{
				ANPCX_TRY(dependencies, InstallDependencies(request));
				std::println("synced {} direct dependencies ({})", dependencies.direct.size(), request.buildType);
				return 0;
			}
			if (options.build.isLocked)
			{
				return Fail("`anpcx " + command + "` changes anpcx.lock and cannot be --locked", ErrorKind::Usage);
			}
			ANPCX_CHECK(LockDependencies(request, command == "lock"));
			std::println("wrote {}", request.lockfile.string());
			return 0;
		}

		Result<int> Clean(const Options& options)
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
			if (!build.preset.empty() || !build.target.empty() || !build.buildDirectory.empty() || !build.system.empty() ||
			    !build.generator.empty() || (!build.provider.empty() && (build.provider != "conan")))
			{
				return Fail("--preset, --target, --build-dir, --system, --generator and vcpkg do not apply to a single file", ErrorKind::Usage);
			}
			ANPCX_TRY(script, BuildScript(Operands(options).front(), options.packages, options.build));
			return RunProgram(script.binary, options.passthrough);
		}

		Result<int> RunMesonTests(const Options& options, const Report& report)
		{
			std::vector<std::string> arguments{ "test", "-C", report.buildDirectory.string(), "--no-rebuild", "--print-errorlogs" };
			arguments.insert(arguments.end(), options.passthrough.begin(), options.passthrough.end());
			ANPCX_TRY(code, RunProgram("meson", arguments));
			return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
		}

		Result<int> RunTests(const Options& options, const Report& report)
		{
			if (fs::exists(report.buildDirectory / "meson-info"))
			{
				return RunMesonTests(options, report);
			}
			const auto ctest = Which("ctest");
			if (!ctest)
			{
				return Fail("ctest not found on PATH");
			}
			std::vector<std::string> arguments{ "--test-dir", report.buildDirectory.string(), "--output-on-failure" };
			if (!report.configuration.empty())
			{
				arguments.insert(arguments.end(), { "-C", report.configuration });
			}
			if (options.build.jobs != 0)
			{
				arguments.insert(arguments.end(), { "-j", std::to_string(options.build.jobs) });
			}
			arguments.insert(arguments.end(), options.passthrough.begin(), options.passthrough.end());
			ANPCX_TRY(code, RunProgram(*ctest, arguments));
			return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
		}

		Result<int> BuildProject(const Options& options)
		{
			const auto& command = options.words.front();
			if ((command == "profile") && (Operands(options) != std::vector<std::string>{ "build" }))
			{
				return Fail("usage: anpcx profile build", ErrorKind::Usage);
			}
			ANPCX_TRY(project, CurrentProject());
			if ((command == "test") && project.IsGenerated())
			{
				return Fail("tests are not supported for anpcx.toml projects yet", ErrorKind::NotImplemented);
			}
			ANPCX_TRY(report, Build(project, options.build));
			if (options.isJson && ((command == "build") || (command == "profile")))
			{
				std::println("{}", ToJson(report));
				return 0;
			}
			if (command == "profile")
			{
				PrintProfile(report);
				return 0;
			}
			std::println(stderr, "{}", Summary(report));
			if (command == "test")
			{
				return RunTests(options, report);
			}
			if (command == "run")
			{
				ANPCX_TRY(program, FindExecutable(report.buildDirectory, options.build.target, report.configuration));
				return RunProgram(program, options.passthrough);
			}
			return 0;
		}

		struct Entry
		{
			std::string_view name;
			Result<int> (*handler)(const Options&);
		};

		constexpr std::array Commands{ Entry{ .name = "init", .handler = Init },
			                           Entry{ .name = "inspect", .handler = Inspect },
			                           Entry{ .name = "doctor", .handler = Doctor },
			                           Entry{ .name = "env", .handler = ShowEnvironment },
			                           Entry{ .name = "cache", .handler = Cache },
			                           Entry{ .name = "add", .handler = EditDependencies },
			                           Entry{ .name = "remove", .handler = EditDependencies },
			                           Entry{ .name = "sync", .handler = Dependency },
			                           Entry{ .name = "lock", .handler = Dependency },
			                           Entry{ .name = "update", .handler = Dependency },
			                           Entry{ .name = "clean", .handler = Clean },
			                           Entry{ .name = "build", .handler = BuildProject },
			                           Entry{ .name = "run", .handler = BuildProject },
			                           Entry{ .name = "test", .handler = BuildProject },
			                           Entry{ .name = "profile", .handler = BuildProject } };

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
		options.build.isLoggingToStderr = options.isJson || (name == "run");
		if (isRunningFile)
		{
			return RunFile(options);
		}
		const auto* const entry = std::ranges::find(Commands, name, &Entry::name);
		if (entry != Commands.end())
		{
			return entry->handler(options);
		}
		if (std::ranges::contains(Planned, name))
		{
			return Fail("`anpcx " + name + "` is not implemented yet", ErrorKind::NotImplemented);
		}
		return Fail("unknown command " + name + " (see `anpcx --help`)", ErrorKind::Usage);
	}
}
