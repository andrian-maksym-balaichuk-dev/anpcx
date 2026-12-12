#include <anpcx/build/Build.h>

#include <anpcx/core/Sha256.h>
#include <anpcx/core/Text.h>
#include <anpcx/system/FileSystem.h>
#include <anpcx/system/Process.h>

#include <chrono>
#include <thread>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		double SecondsSince(const Clock::time_point start)
		{
			return std::chrono::duration<double>{ Clock::now() - start }.count();
		}

		// The value of NAME:TYPE=value in CMakeCache.txt.
		std::string CacheValue(const std::string& cache, const std::string_view name)
		{
			for (auto at = cache.find(name); at != std::string::npos; at = cache.find(name, at + 1))
			{
				const auto colon = at + name.size();
				if (((at != 0) && (cache.at(at - 1) != '\n')) || (colon >= cache.size()) || (cache.at(colon) != ':'))
				{
					continue;
				}
				const auto equals = cache.find('=', colon);
				return cache.substr(equals + 1, cache.find('\n', equals) - equals - 1);
			}
			return {};
		}

		// A view of one Build call; it never outlives the references.
		// NOLINTBEGIN(cppcoreguidelines-avoid-const-or-ref-data-members)
		struct Session
		{
			const Project& project;
			const BuildOptions& options;
			fs::path cmake;
			fs::path directory;
			std::string cache; // contents of CMakeCache.txt
			bool isOwned{ true };
			bool isUserConfigured{ false };
			std::string configuration; // only for multi-configuration generators
		};
		// NOLINTEND(cppcoreguidelines-avoid-const-or-ref-data-members)

		fs::path BuildDirectory(const Project& project, const BuildOptions& options)
		{
			if (!options.buildDirectory.empty())
			{
				return fs::absolute(options.buildDirectory);
			}
			auto name = ConfigName(project, options);
			if (!options.preset.empty())
			{
				name = "preset-" + options.preset;
			}
			return project.state / "build" / (name.empty() ? "default" : name);
		}

		Result<> PrepareDirectories(const Session& session)
		{
			ANPCX_CHECK(PrepareState(session.project));
			std::error_code error;
			std::filesystem::create_directories(session.directory, error);
			if (error)
			{
				return Fail("cannot create " + session.directory.string() + ": " + error.message());
			}
			return {};
		}

		constexpr std::string_view ToolchainDefinition{ "CMAKE_TOOLCHAIN_FILE" };

		bool IsToolchainDefinition(const std::string_view definition)
		{
			return definition.starts_with(ToolchainDefinition) && (definition.size() > ToolchainDefinition.size()) &&
			    ((definition[ToolchainDefinition.size()] == '=') || (definition[ToolchainDefinition.size()] == ':'));
		}

		// The toolchain the user chose with -D or the environment, as CMake would pick it.
		fs::path UserToolchain(const Session& session)
		{
			auto chosen = GetEnvironment(std::string{ ToolchainDefinition });
			for (const auto& definition : session.options.definitions)
			{
				if (IsToolchainDefinition(definition))
				{
					chosen = definition.substr(definition.find('=') + 1);
				}
			}
			return chosen.empty() ? fs::path{} : session.project.root / chosen;
		}

		// A preset's toolchain cannot be composed with Conan's, and replacing it silently would be wrong.
		// shortcut: any toolchain in the preset files counts, not only the chosen preset's.
		Result<> CheckPresetToolchain(const Session& session)
		{
			if (session.options.preset.empty() || !UserToolchain(session).empty())
			{
				return {};
			}
			for (const auto* const file : { "CMakePresets.json", "CMakeUserPresets.json" })
			{
				const auto text = ReadFile(session.project.root / file).value_or("");
				const auto isOwn = text.contains("toolchainFile") || text.contains(ToolchainDefinition);
				if (isOwn && !text.contains("conan_toolchain.cmake"))
				{
					return Fail(
					    std::string{ file } +
					    " sets a toolchain and the conanfile needs Conan's; pass yours with "
					    "-DCMAKE_TOOLCHAIN_FILE=<file> so that both apply");
				}
			}
			return {};
		}

		Result<Dependencies> PrepareDependencies(const Session& session, Report& report)
		{
			if (session.isUserConfigured)
			{
				return Dependencies{};
			}
			ANPCX_TRY(request, CreateDependencyRequest(session.project, session.options));
			if (request.conanfile.empty())
			{
				return Dependencies{};
			}
			ANPCX_CHECK(CheckPresetToolchain(session));
			request.userToolchain = UserToolchain(session);
			const auto start = Clock::now();
			ANPCX_TRY(dependencies, InstallDependencies(request));
			report.dependencySeconds = SecondsSince(start);
			report.hasInstalledDependencies = dependencies.isFreshInstall;
			return dependencies;
		}

		std::vector<std::string> ConfigureArguments(const Session& session, const fs::path& source, const Dependencies& dependencies)
		{
			const auto& options = session.options;
			std::vector<std::string> arguments{ "-S", source.string(), "-B", session.directory.string() };
			if (!options.preset.empty())
			{
				arguments.insert(arguments.end(), { "--preset", options.preset });
			}
			else if (!session.isUserConfigured)
			{
				if (GetEnvironment("CMAKE_GENERATOR").empty() && Which("ninja"))
				{
					arguments.insert(arguments.end(), { "-G", "Ninja" });
				}
				if (const auto config = ConfigName(session.project, options); !config.empty())
				{
					arguments.push_back("-DCMAKE_BUILD_TYPE=" + config);
				}
			}
			if (!dependencies.toolchain.empty())
			{
				arguments.push_back("-DCMAKE_TOOLCHAIN_FILE=" + dependencies.toolchain.string());
			}
			for (const auto& definition : options.definitions)
			{
				// Conan's toolchain includes the user's, so passing it again would drop Conan's.
				if (dependencies.toolchain.empty() || !IsToolchainDefinition(definition))
				{
					arguments.push_back("-D" + definition);
				}
			}
			return arguments;
		}

		bool IsCacheAllowed(const Session& session)
		{
			const auto& manifest = session.project.manifest;
			return session.options.isCacheAllowed && (!manifest || manifest->cache);
		}

		// Environment variables initialise the launcher without overriding the project's own setting.
		Environment LauncherEnvironment(const Session& session)
		{
			Environment environment;
			if (!IsCacheAllowed(session))
			{
				return environment;
			}
			auto tool = Which("ccache");
			if (!tool)
			{
				tool = Which("sccache");
			}
			for (const auto* const name : { "CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER" })
			{
				if (tool && GetEnvironment(name).empty())
				{
					environment[name] = tool->string();
				}
			}
			return environment;
		}

		std::string PresetInputs(const Session& session)
		{
			std::string inputs;
			if (session.options.preset.empty())
			{
				return inputs;
			}
			for (const auto* const file : { "CMakePresets.json", "CMakeUserPresets.json" })
			{
				const auto text = ReadFile(session.project.root / file).value_or("");
				inputs += text + '\0';
				// Included preset files are not tracked, so never treat them as unchanged.
				if (text.contains("\"include\""))
				{
					inputs += std::to_string(Clock::now().time_since_epoch().count());
				}
			}
			return inputs;
		}

		// Everything Anpcx controls. The build system CMake generated re-runs configure by itself
		// when CMakeLists.txt or an included file changes.
		std::string
		ConfigureInputs(const Session& session, const std::vector<std::string>& arguments, const Environment& launcher, const Dependencies& dependencies)
		{
			auto inputs = FileStamp(session.cmake);
			inputs += IsCacheAllowed(session) ? "cache" : "nocache";
			for (const auto& argument : arguments) { inputs += '\0' + argument; }
			for (const auto& [name, value] : launcher)
			{
				inputs += '\0';
				inputs += name;
				inputs += value;
			}
			for (const auto* const name : { "CC", "CXX", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "CMAKE_GENERATOR",
			                                "CMAKE_TOOLCHAIN_FILE", "CMAKE_PREFIX_PATH", "CMAKE_C_COMPILER_LAUNCHER",
			                                "CMAKE_CXX_COMPILER_LAUNCHER", "SDKROOT", "DEVELOPER_DIR", "MACOSX_DEPLOYMENT_TARGET" })
			{
				inputs += '\0' + GetEnvironment(name);
			}
			std::error_code error;
			inputs += fs::read_symlink("/var/db/xcode_select_link", error).string();
			inputs += PresetInputs(session);
			if (!dependencies.toolchain.empty())
			{
				inputs += ReadFile(dependencies.toolchain).value_or("");
			}
			return inputs;
		}

		std::string Stamp(const std::string& inputs, const std::string& cache)
		{
			auto stamp = Sha256(inputs);
			for (const auto* const name : { "CMAKE_C_COMPILER", "CMAKE_CXX_COMPILER" })
			{
				if (const auto compiler = CacheValue(cache, name); !compiler.empty())
				{
					stamp += "\n" + FileStamp(compiler);
				}
			}
			return stamp;
		}

		bool IsConfigureNeeded(const Session& session, const std::string& inputs)
		{
			if (session.isUserConfigured)
			{
				return !session.options.definitions.empty() || !session.options.preset.empty();
			}
			const auto isGenerated = fs::exists(session.directory / "build.ninja") || fs::exists(session.directory / "Makefile");
			return session.cache.empty() || !isGenerated ||
			    (ReadFile(session.directory / "anpcx-configure.stamp") != Stamp(inputs, session.cache));
		}

		Result<> Configure(Session& session, const Dependencies& dependencies, Report& report)
		{
			auto source = session.project.root;
			if (session.project.IsGenerated())
			{
				ANPCX_TRY(generated, GenerateCMakeLists(session.project, dependencies.direct));
				source = generated;
			}
			const auto arguments = ConfigureArguments(session, source, dependencies);
			const auto launcher = LauncherEnvironment(session);
			const auto inputs = ConfigureInputs(session, arguments, launcher, dependencies);
			if (!IsConfigureNeeded(session, inputs))
			{
				return {};
			}
			std::vector<std::string> command{ session.cmake.string() };
			command.insert(command.end(), arguments.begin(), arguments.end());
			// CMake ignores a new CC, CXXFLAGS or compiler on an existing cache, so Anpcx starts its own over.
			if (session.isOwned && !session.cache.empty())
			{
				command.emplace_back("--fresh");
			}
			ANPCX_CHECK(WriteFile(session.directory / ".cmake/api/v1/query/codemodel-v2", ""));
			const auto stampFile = session.directory / "anpcx-configure.stamp";
			std::error_code error;
			fs::remove(stampFile, error);
			const auto start = Clock::now();
			ANPCX_TRY(code, Run({ .arguments = command, .environment = launcher, .isStdoutToStderr = session.options.isLoggingToStderr }));
			if (code != 0)
			{
				return Fail("cmake configure failed", ErrorKind::Failed);
			}
			report.configureSeconds = SecondsSince(start);
			report.isConfigured = true;
			session.cache = ReadFile(session.directory / "CMakeCache.txt").value_or("");
			if (!session.isUserConfigured)
			{
				ANPCX_CHECK(WriteFile(stampFile, Stamp(inputs, session.cache)));
			}
			return {};
		}

		int ParallelJobs(const Session& session, const bool isNinja)
		{
			auto jobs = session.options.jobs;
			if ((jobs == 0) && session.project.manifest)
			{
				jobs = session.project.manifest->jobs;
			}
			// Make is serial by default; Ninja is not.
			if ((jobs == 0) && !isNinja && GetEnvironment("CMAKE_BUILD_PARALLEL_LEVEL").empty())
			{
				jobs = static_cast<int>(std::max(1U, std::thread::hardware_concurrency()));
			}
			return jobs;
		}

		// Ninja is run directly: going through `cmake --build` adds a process to every no-op build.
		std::vector<std::string> BuildCommand(const Session& session, const bool isNinja)
		{
			const auto ninja = CacheValue(session.cache, "CMAKE_MAKE_PROGRAM");
			const auto isDirect = isNinja && session.configuration.empty() && !ninja.empty() &&
			    GetEnvironment("CMAKE_BUILD_PARALLEL_LEVEL").empty();
			std::vector<std::string> command;
			if (isDirect)
			{
				command = { ninja, "-C", session.directory.string() };
			}
			else
			{
				command = { session.cmake.string(), "--build", session.directory.string() };
				if (!session.configuration.empty())
				{
					command.insert(command.end(), { "--config", session.configuration });
				}
			}
			if (const auto jobs = ParallelJobs(session, isNinja); jobs != 0)
			{
				command.insert(command.end(), { isDirect ? "-j" : "--parallel", std::to_string(jobs) });
			}
			if (!session.options.target.empty())
			{
				if (!isDirect)
				{
					command.emplace_back("--target");
				}
				command.push_back(session.options.target);
			}
			return command;
		}

		// Empty for single-configuration generators, which took CMAKE_BUILD_TYPE when configured.
		std::string Configuration(const Session& session)
		{
			const auto types = CacheValue(session.cache, "CMAKE_CONFIGURATION_TYPES");
			// A single-configuration project may cache the variable for its own use.
			const auto generator = CacheValue(session.cache, "CMAKE_GENERATOR");
			if (types.empty() || (generator == "Ninja") || generator.ends_with("Makefiles"))
			{
				return {};
			}
			const auto chosen = ConfigName(session.project, session.options);
			return chosen.empty() ? types.substr(0, types.find(';')) : chosen;
		}

		// The stats log names one counter per line. Reading it works with every ccache that writes
		// one (`--print-log-stats` needs 4.10) and costs no process.
		CacheStatistics ReadStatistics(const std::string& log)
		{
			CacheStatistics statistics;
			for (const auto line : SplitLines(log))
			{
				statistics.hits += ((line == "direct_cache_hit") || (line == "preprocessed_cache_hit")) ? 1 : 0;
				statistics.misses += (line == "cache_miss") ? 1 : 0;
			}
			return statistics;
		}

		Result<> Compile(const Session& session, Report& report)
		{
			auto launcher = CacheValue(session.cache, "CMAKE_CXX_COMPILER_LAUNCHER");
			if (launcher.empty())
			{
				launcher = CacheValue(session.cache, "CMAKE_C_COMPILER_LAUNCHER");
			}
			report.compilerCache = fs::path{ launcher }.filename().string();
			report.isNinja = CacheValue(session.cache, "CMAKE_GENERATOR").starts_with("Ninja");

			Environment environment;
			const auto statisticsLog = session.directory / "anpcx-ccache-stats.log";
			if (report.compilerCache == "ccache")
			{
				std::error_code error;
				fs::remove(statisticsLog, error);
				environment["CCACHE_STATSLOG"] = statisticsLog.string();
			}
			const auto ninjaLog = session.directory / ".ninja_log";
			const auto before = ReadFile(ninjaLog).value_or("");
			const auto start = Clock::now();
			ANPCX_TRY(
			    code,
			    Run({ .arguments = BuildCommand(session, report.isNinja),
			          .environment = environment,
			          .isStdoutToStderr = session.options.isLoggingToStderr }));
			report.buildSeconds = SecondsSince(start);
			if (code != 0)
			{
				return Fail("build failed", ErrorKind::Failed);
			}
			if (report.isNinja)
			{
				report.steps = NewNinjaSteps(before, ReadFile(ninjaLog).value_or(""));
			}
			if (report.compilerCache == "ccache")
			{
				if (const auto log = ReadFile(statisticsLog))
				{
					report.statistics = ReadStatistics(*log);
				}
			}
			return {};
		}
	}

	Result<Report> Build(const Project& project, const BuildOptions& options)
	{
		const auto cmake = Which("cmake");
		if (!cmake)
		{
			return Fail("cmake not found on PATH");
		}
		if (!options.preset.empty() && !IsValidName(options.preset))
		{
			return Fail("invalid preset name", ErrorKind::Usage);
		}
		Session session{ .project = project,
			             .options = options,
			             .cmake = *cmake,
			             .directory = BuildDirectory(project, options),
			             .isOwned = options.buildDirectory.empty() };
		ANPCX_CHECK(PrepareDirectories(session));
		// Best effort: with no usable cache there is nothing in it to protect.
		auto inUse = FileLock::Acquire(CacheUseLock(), FileLock::Mode::Shared);
		ANPCX_TRY(lock, FileLock::Acquire(project.state / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		session.cache = ReadFile(session.directory / "CMakeCache.txt").value_or("");
		session.isUserConfigured = !session.isOwned && !session.cache.empty();

		Report report{ .buildDirectory = session.directory };
		ANPCX_TRY(dependencies, PrepareDependencies(session, report));
		ANPCX_CHECK(Configure(session, dependencies, report));
		session.configuration = Configuration(session);
		ANPCX_CHECK(Compile(session, report));
		report.configuration = session.configuration;
		if (inUse)
		{
			report.lease = std::move(*inUse);
		}
		report.peakChildKib = PeakChildMemoryKib();
		return report;
	}
}
