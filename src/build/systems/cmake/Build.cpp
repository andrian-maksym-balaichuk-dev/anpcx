#include <build/systems/cmake/Build.h>

#include <build/Definition.h>
#include <build/systems/cmake/Preset.h>
#include <build/systems/cmake/Project.h>
#include <core/Hash.h>
#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <registry/Registry.h>
#include <toolchain/Compiler.h>

#include <nlohmann/json.hpp>

#include <chrono>
#include <cstdio>
#include <thread>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		Seconds SecondsSince(const Clock::time_point start)
		{
			return Clock::now() - start;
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
				return cache.substr(equals + 1, cache.find_first_of("\r\n", equals) - equals - 1); // CRLF on Windows
			}
			return {};
		}

		// A view of one Build call; it never outlives the references.
		// NOLINTBEGIN(cppcoreguidelines-avoid-const-or-ref-data-members)
		struct Session
		{
			const Project& project;
			const BuildOptions& options;
			const BuildRequest& request;
			fs::path cmake;
			fs::path directory;
			std::string cache; // contents of CMakeCache.txt
			bool isOwned{ true };
			bool isUserConfigured{ false };
			std::string configuration; // only for multi-configuration generators
		};
		// NOLINTEND(cppcoreguidelines-avoid-const-or-ref-data-members)

		constexpr std::string_view ToolchainDefinition{ "CMAKE_TOOLCHAIN_FILE" };

		bool IsToolchainDefinition(const std::string_view definition)
		{
			return definition.substr(0, definition.find_first_of(":=")) == ToolchainDefinition;
		}

		// The toolchain the user chose with -D or the environment, as CMake would pick it.
		fs::path UserToolchain(const Project& project, const BuildOptions& options)
		{
			const auto chosen =
			    DefinedValue(options, ToolchainDefinition).value_or(GetEnvironment(std::string{ ToolchainDefinition }));
			return chosen.empty() ? fs::path{} : project.root / chosen;
		}

		// The file the selected preset names, for a provider to include in its own toolchain.
		fs::path PresetFile(const Project& project, const BuildOptions& options, const std::optional<ResolvedPreset>& preset)
		{
			if (!preset || !preset->toolchain || preset->toolchain->contains("${") || !UserToolchain(project, options).empty())
			{
				return {};
			}
			const auto file = project.root / *preset->toolchain;
			std::error_code error;
			return fs::is_regular_file(file, error) ? file : fs::path{};
		}

		constexpr std::size_t IdentityLength{ 8 };

		constexpr std::string_view GeneratorFile{ "anpcx-generator" };

		// One directory per build type or preset in each environment; another generator gets its own beside it.
		fs::path BuildDirectory(const Project& project, const BuildOptions& options, const std::string_view generator)
		{
			if (!options.buildDirectory.empty())
			{
				return fs::absolute(options.buildDirectory);
			}
			std::string name{ ToString(options.configuration.buildType) };
			if (!options.preset.empty())
			{
				name = "preset-" + options.preset;
			}
			name = (name.empty() ? "default" : name) + options.environment;
			if (generator.empty())
			{
				return project.state / "build" / name;
			}
			const auto own = project.state / "build" / (name + "-" + Sha256(std::string{ generator }).substr(0, IdentityLength));
			std::error_code error;
			const auto recorded = ReadFile(project.state / "build" / name / GeneratorFile);
			const auto isShared = !fs::exists(own, error) && (!recorded || (*recorded == generator));
			return isShared ? project.state / "build" / name : own;
		}

		Result<> PrepareDirectories(const Session& session)
		{
			std::error_code error;
			std::filesystem::create_directories(session.directory, error);
			if (error)
			{
				return Fail("cannot create " + session.directory.string() + ": " + error.message());
			}
			return {};
		}

		// The toolchain the selected preset sets, unless the user passed one that wins over it.
		std::vector<PresetToolchain>
		PresetToolchains(const Project& project, const BuildOptions& options, const std::optional<ResolvedPreset>& preset)
		{
			std::vector<PresetToolchain> found;
			if (options.preset.empty() || !UserToolchain(project, options).empty())
			{
				return found;
			}
			if (preset)
			{
				if (preset->toolchain)
				{
					found.push_back({ .file = "preset " + options.preset, .references = { *preset->toolchain } });
				}
				return found;
			}
			// The preset could not be read, so any toolchain may be its own.
			for (const auto* const file : { "CMakePresets.json", "CMakeUserPresets.json" })
			{
				const auto text = ReadFile(project.root / file).value_or("");
				if (text.contains("toolchainFile") || text.contains(ToolchainDefinition) || text.contains("\"include\""))
				{
					found.push_back({ .file = file });
				}
			}
			return found;
		}

		// The registered generator behind the name CMake recorded.
		const GeneratorEntry* FindGenerator(const Session& session, const std::string_view cmakeName)
		{
			for (const auto& binding : CMakeSystem::Descriptor().generators)
			{
				if (binding.name == cmakeName)
				{
					return FindById(session.request.generators, binding.id.value);
				}
			}
			return nullptr;
		}

		bool IsMultiConfiguration(const Session& session)
		{
			// A single-configuration project may cache the variable for its own use.
			const auto generator = CacheValue(session.cache, "CMAKE_GENERATOR");
			const auto* const known = FindGenerator(session, generator);
			const auto isSingle = (known != nullptr) && !known->descriptor.traits.Has(GeneratorTrait::MultiConfiguration);
			return !isSingle && !generator.ends_with("Makefiles") &&
			    !CacheValue(session.cache, "CMAKE_CONFIGURATION_TYPES").empty();
		}

		// Whether the user asked for another build type than their own directory has. A type anpcx inferred is no
		// reason to change it, and a multi-configuration directory takes the type when it builds.
		bool IsOtherTypeAsked(const Session& session)
		{
			const auto& [type, isInferred, jobs] = session.options.configuration;
			return (type != BuildType::Default) && !isInferred && !IsMultiConfiguration(session) &&
			    (ParseBuildType(CacheValue(session.cache, "CMAKE_BUILD_TYPE")) != type);
		}

		// What the chosen generator's build tool reads first.
		bool HasBuildFile(const Session& session)
		{
			const auto generator = CacheValue(session.cache, "CMAKE_GENERATOR");
			const auto project = CacheValue(session.cache, "CMAKE_PROJECT_NAME");
			const auto has = [&](const std::string& name) { return fs::exists(session.directory / name); };
			if (generator.starts_with("Ninja"))
			{
				return has("build.ninja");
			}
			if (generator.ends_with("Makefiles"))
			{
				return has("Makefile");
			}
			if (generator == "Xcode")
			{
				return has(project + ".xcodeproj");
			}
			if (generator.starts_with("Visual Studio"))
			{
				return has(project + ".sln") || has(project + ".slnx");
			}
			return true; // an unknown file; the stamp still says that configure finished
		}

		// The provider's definitions, then the user's, which win.
		void AppendDefinitions(std::vector<std::string>& arguments, const Session& session, const PackageEnvironment& dependencies)
		{
			const auto* const integration = std::get_if<ToolchainFile>(&dependencies.integration);
			const auto [toolchain, chainloadVariable, definitions] = (integration != nullptr) ? *integration : ToolchainFile{};
			if (!toolchain.empty())
			{
				arguments.push_back("-DCMAKE_TOOLCHAIN_FILE=" + toolchain.string());
				if (const auto own = UserToolchain(session.project, session.options); !own.empty() && !chainloadVariable.empty())
				{
					arguments.push_back("-D" + chainloadVariable + "=" + own.string());
				}
			}
			for (const auto& definition : definitions) { arguments.push_back("-D" + definition); }
			for (const auto& definition : session.options.definitions)
			{
				// The provider's toolchain includes the user's, so passing it again would drop the provider's.
				if (toolchain.empty() || !IsToolchainDefinition(definition))
				{
					arguments.push_back("-D" + definition);
				}
			}
		}

		std::vector<std::string> ConfigureArguments(const Session& session, const fs::path& source, const PackageEnvironment& dependencies)
		{
			const auto& options = session.options;
			std::vector<std::string> arguments{ "-S", source.string(), "-B", session.directory.string() };
			if (!options.preset.empty())
			{
				arguments.insert(arguments.end(), { "--preset", options.preset });
			}
			else if (!session.isUserConfigured)
			{
				// A configured directory keeps the generator it has.
				const auto configured = session.isOwned ? std::string{} : CacheValue(session.cache, "CMAKE_GENERATOR");
				const auto* const planned = std::get_if<RegisteredGenerator>(&session.request.generator);
				if (options.components.generator.empty() && (!configured.empty() || (planned != nullptr)))
				{
					arguments.insert(arguments.end(), { "-G", configured.empty() ? std::string{ planned->name } : configured });
				}
			}
			// For a preset it is set only when the user asked; the dependencies are prepared for the same type.
			const auto isGiven = (options.configuration.buildType != BuildType::Default) &&
			    (!options.preset.empty() || !session.isUserConfigured);
			if (isGiven || IsOtherTypeAsked(session))
			{
				arguments.push_back("-DCMAKE_BUILD_TYPE=" + std::string{ ToString(options.configuration.buildType) });
			}
			if (!options.components.generator.empty())
			{
				arguments.insert(arguments.end(), { "-G", options.components.generator });
			}
			AppendDefinitions(arguments, session, dependencies);
			arguments.insert(arguments.end(), options.systemArguments.begin(), options.systemArguments.end());
			return arguments;
		}

		// Environment variables initialise the launcher without overriding the project's own setting.
		Environment LauncherEnvironment(const Session& session)
		{
			Environment environment;
			const auto& cache = session.request.cache;
			for (const auto* const name : { "CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER" })
			{
				if ((cache.entry != nullptr) && (!session.options.components.cache.empty() || GetEnvironment(name).empty()))
				{
					environment[name] = cache.program.string();
				}
			}
			// Where clang-tidy, clangd and cppcheck learn how each file is compiled.
			if (GetEnvironment("CMAKE_EXPORT_COMPILE_COMMANDS").empty())
			{
				environment["CMAKE_EXPORT_COMPILE_COMMANDS"] = "ON";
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
			const auto preset = ResolvePreset(session.project.root, session.options.preset);
			const auto isTracked = preset && preset->isComplete;
			const auto files = isTracked ?
			    preset->files :
			    std::vector<fs::path>{ session.project.root / "CMakePresets.json", session.project.root / "CMakeUserPresets.json" };
			for (const auto& file : files) { inputs += file.string() + '\0' + ReadFile(file).value_or("") + '\0'; }
			// What cannot be followed is never treated as unchanged.
			if (!isTracked && inputs.contains("\"include\""))
			{
				inputs += std::to_string(Clock::now().time_since_epoch().count());
			}
			return inputs;
		}

		// What configuring depends on, each part under the name `why --rebuild` says.
		using Inputs = std::vector<std::pair<std::string, std::string>>;

		// Everything Anpcx controls. The build system CMake generated re-runs configure by itself
		// when CMakeLists.txt or an included file changes.
		Inputs ConfigureInputs(const Session& session, const std::vector<std::string>& arguments, const Environment& launcher, const PackageEnvironment& dependencies)
		{
			std::string command;
			for (const auto& argument : arguments) { command += argument + '\0'; }
			std::string launchers;
			for (const auto& [name, value] : launcher) { launchers += name + value + '\0'; }
			Inputs inputs{ { "the cmake program", FileStamp(session.cmake) },
				           { "whether a compiler cache is used", (session.request.cache.policy == CachePolicy::Use) ? "yes" : "no" },
				           { "the configure arguments", std::move(command) },
				           { "the compiler launcher", std::move(launchers) } };
			for (const auto* const name :
			     { "CC", "CXX", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "CMAKE_GENERATOR", "CMAKE_BUILD_TYPE",
			       "CMAKE_CONFIGURATION_TYPES", "CMAKE_TOOLCHAIN_FILE", "CMAKE_PREFIX_PATH", "CMAKE_C_COMPILER_LAUNCHER",
			       "CMAKE_CXX_COMPILER_LAUNCHER", "SDKROOT", "DEVELOPER_DIR", "MACOSX_DEPLOYMENT_TARGET" })
			{
				inputs.emplace_back(name, GetEnvironment(name));
			}
			for (const auto name : session.request.providerVariables)
			{
				inputs.emplace_back(name, GetEnvironment(std::string{ name }));
			}
			inputs.emplace_back("the selected system toolchain", SelectedToolchain());
			inputs.emplace_back("the preset files", PresetInputs(session));
			const auto* const toolchain = std::get_if<ToolchainFile>(&dependencies.integration);
			inputs.emplace_back("the dependencies", (toolchain != nullptr) ? ReadFile(toolchain->path).value_or("") : "");
			return inputs;
		}

		// One "hash name" line for each input and compiler.
		std::string Stamp(const Inputs& inputs, const std::string& cache)
		{
			std::string stamp;
			for (const auto& [name, value] : inputs) { stamp += Sha256(value) + " " + name + "\n"; }
			for (const auto* const name : { "CMAKE_C_COMPILER", "CMAKE_CXX_COMPILER" })
			{
				if (const auto compiler = CacheValue(cache, name); !compiler.empty())
				{
					stamp += Sha256(FileStamp(compiler)) + " " + name + "\n";
				}
			}
			return stamp;
		}

		// The names whose line is not in the other stamp.
		std::vector<std::string> ChangedInputs(const std::string& before, const std::string& after)
		{
			std::vector<std::string> changed;
			for (const auto line : SplitLines(after))
			{
				if (!line.empty() && !before.contains(line))
				{
					changed.emplace_back(line.substr(line.find(' ') + 1));
				}
			}
			return changed;
		}

		bool IsConfigureNeeded(const Session& session, const Inputs& inputs)
		{
			if (session.isUserConfigured)
			{
				return !session.options.definitions.empty() || !session.options.preset.empty() || IsOtherTypeAsked(session);
			}
			// A preset in a directory the user owns is always applied.
			if (!session.isOwned && !session.options.preset.empty())
			{
				return true;
			}
			return session.cache.empty() || !HasBuildFile(session) ||
			    (ReadFile(session.directory / "anpcx-configure.stamp") != Stamp(inputs, session.cache));
		}

		// What configuring and compiling would redo. Writes nothing into the build directory.
		Result<> Explain(Session& session, const PackageEnvironment& dependencies, BuildResult& report)
		{
			auto source = session.project.root;
			if (session.project.IsGenerated())
			{
				ANPCX_TRY(generated, GenerateCMakeLists(session.project, dependencies.targets, "gen" + session.options.environment));
				source = generated;
			}
			const auto arguments = ConfigureArguments(session, source, dependencies);
			const auto inputs = ConfigureInputs(session, arguments, LauncherEnvironment(session), dependencies);
			report.compiler = CacheValue(session.cache, "CMAKE_CXX_COMPILER");
			if (IsConfigureNeeded(session, inputs))
			{
				const auto before = ReadFile(session.directory / "anpcx-configure.stamp");
				if (session.cache.empty() || !HasBuildFile(session))
				{
					report.reasons.emplace_back("configure: the build directory has not been configured");
				}
				else if (before)
				{
					for (const auto& name : ChangedInputs(*before, Stamp(inputs, session.cache)))
					{
						report.reasons.push_back("configure: " + name + " changed");
					}
				}
				else
				{
					report.reasons.emplace_back("configure: you asked for it in a directory anpcx did not configure");
				}
				return {};
			}
			const auto* const generator = FindGenerator(session, CacheValue(session.cache, "CMAKE_GENERATOR"));
			const auto program = CacheValue(session.cache, "CMAKE_MAKE_PROGRAM");
			if ((generator == nullptr) || (generator->descriptor.id.value != "ninja") || program.empty())
			{
				report.reasons.emplace_back("configure: nothing anpcx controls changed (only Ninja says why a file is rebuilt)");
				return {};
			}
			report.reasons.emplace_back("configure: nothing anpcx controls changed; Ninja's own reasons follow");
			// Ninja prints them on stderr.
			ANPCX_TRY(code, Run({ .arguments = { program, "-C", session.directory.string(), "-n", "-d", "explain" }, .output = OutputRouting::Stderr }));
			static_cast<void>(code);
			return {};
		}

		Result<> Configure(Session& session, const PackageEnvironment& dependencies, BuildResult& report)
		{
			const auto configured = CacheValue(session.cache, "CMAKE_GENERATOR");
			const auto& chosen = session.options.components.generator;
			if (!session.isOwned && !configured.empty() && !chosen.empty() && (configured != chosen))
			{
				return Fail("this --build-dir is configured for " + configured);
			}
			auto source = session.project.root;
			if (session.project.IsGenerated())
			{
				ANPCX_TRY(generated, GenerateCMakeLists(session.project, dependencies.targets, "gen" + session.options.environment));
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
			// An empty stamp still says that anpcx configures this directory.
			std::error_code error;
			if (session.isOwned)
			{
				fs::remove(stampFile, error);
			}
			else if (!session.isUserConfigured)
			{
				ANPCX_CHECK(WriteFile(stampFile, ""));
			}
			const auto start = Clock::now();
			ANPCX_TRY(code, Run({ .arguments = command, .environment = launcher, .output = session.options.toolOutput }));
			if (code != 0)
			{
				return Fail({ .message = "cmake configure failed", .kind = ErrorKind::Failed, .code = "configure-failed" });
			}
			report.configureTime = SecondsSince(start);
			report.configure = ConfigureStatus::Performed;
			session.cache = ReadFile(session.directory / "CMakeCache.txt").value_or("");
			if (!session.isUserConfigured)
			{
				ANPCX_CHECK(WriteFile(stampFile, Stamp(inputs, session.cache)));
			}
			return {};
		}

		Jobs ParallelJobs(const Session& session, const GeneratorEntry* const generator)
		{
			auto jobs = session.options.configuration.jobs;
			if ((jobs == Jobs::Automatic) && session.project.manifest)
			{
				jobs = session.project.manifest->jobs;
			}
			// Make is serial by default; Ninja is not.
			const auto isParallel = (generator != nullptr) && generator->descriptor.traits.Has(GeneratorTrait::ParallelByDefault);
			if ((jobs == Jobs::Automatic) && !isParallel && GetEnvironment("CMAKE_BUILD_PARALLEL_LEVEL").empty())
			{
				jobs = static_cast<Jobs>(std::max(1U, std::thread::hardware_concurrency()));
			}
			return jobs;
		}

		std::vector<std::string> BuildCommand(const Session& session, const GeneratorEntry* const generator)
		{
			const auto program = CacheValue(session.cache, "CMAKE_MAKE_PROGRAM");
			const auto jobs = ParallelJobs(session, generator);
			if ((generator != nullptr) && (generator->command != nullptr) && !program.empty() &&
			    GetEnvironment("CMAKE_BUILD_PARALLEL_LEVEL").empty())
			{
				return generator->command(
				    { .program = program,
				      .directory = session.directory,
				      .jobs = jobs,
				      .target = session.options.target,
				      .configuration = session.configuration });
			}
			std::vector<std::string> command{ session.cmake.string(), "--build", session.directory.string() };
			if (!session.configuration.empty())
			{
				command.insert(command.end(), { "--config", session.configuration });
			}
			// Given --parallel, CMake 4.5 adds -Otarget, which crashes GNU Make 4.4 on Windows (Savannah bug 64806).
			// shortcut: with CMAKE_BUILD_PARALLEL_LEVEL set CMake still adds it; drop this once a fixed Make is common.
			const auto isNativeFlag = (CurrentHost() == HostOS::Windows) && (generator != nullptr) &&
			    (generator->descriptor.id.value == "makefiles");
			const auto count = std::to_string(std::to_underlying(jobs));
			if ((jobs != Jobs::Automatic) && !isNativeFlag)
			{
				command.insert(command.end(), { "--parallel", count });
			}
			if (!session.options.target.empty())
			{
				command.insert(command.end(), { "--target", session.options.target });
			}
			if ((jobs != Jobs::Automatic) && isNativeFlag)
			{
				command.insert(command.end(), { "--", "-j" + count });
			}
			return command;
		}

		// Empty for single-configuration generators, which took CMAKE_BUILD_TYPE when configured.
		std::string Configuration(const Session& session, const BuildType prepared)
		{
			if (!IsMultiConfiguration(session))
			{
				return {};
			}
			const auto types = CacheValue(session.cache, "CMAKE_CONFIGURATION_TYPES");
			// Dependencies were installed for one type; building another would not find them.
			auto chosen = session.options.configuration.buildType;
			chosen = (chosen == BuildType::Default) ? prepared : chosen;
			return (chosen == BuildType::Default) ? types.substr(0, types.find(';')) : std::string{ ToString(chosen) };
		}

		Result<> Compile(const Session& session, BuildResult& report)
		{
			auto launcher = CacheValue(session.cache, "CMAKE_CXX_COMPILER_LAUNCHER");
			if (launcher.empty())
			{
				launcher = CacheValue(session.cache, "CMAKE_C_COMPILER_LAUNCHER");
			}
			// Windows finds it as "ccache.EXE"; the components are named without the suffix.
			const fs::path program{ launcher };
			report.compilerCache = ((CurrentHost() == HostOS::Windows) ? program.stem() : program.filename()).string();
			const auto* const generator = FindGenerator(session, CacheValue(session.cache, "CMAKE_GENERATOR"));
			const auto* const cache = FindById(session.request.caches, report.compilerCache);
			const auto isMeasured = (cache != nullptr) && (cache->read != nullptr);

			Environment environment;
			const auto statisticsLog = session.directory / "anpcx-ccache-stats.log";
			if (isMeasured)
			{
				std::error_code error;
				fs::remove(statisticsLog, error);
				environment[std::string{ cache->statisticsVariable }] = statisticsLog.string();
			}
			ANPCX_CHECK(CheckHeaders(session.request, generator, session.directory, environment));
			const auto isLogged = (generator != nullptr) && (generator->steps != nullptr);
			const auto stepLog = session.directory / (isLogged ? generator->log : std::string_view{});
			const auto mark = isLogged ? MarkEnd(stepLog) : FileMark{};
			const auto start = Clock::now();
			ANPCX_TRY(
			    code,
			    Run({ .arguments = BuildCommand(session, generator),
			          .environment = environment,
			          .output = session.options.toolOutput }));
			report.buildTime = SecondsSince(start);
			if (code != 0)
			{
				return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
			}
			if (isLogged)
			{
				if (const auto appended = ReadAppended(stepLog, mark))
				{
					report.steps = generator->steps("", *appended);
				}
				// Ninja replaced the log to compact it: what is new is what the old one did not have.
				else if (const auto before = ReadMarked(mark))
				{
					report.steps = generator->steps(*before, ReadFile(stepLog).value_or(""));
				}
			}
			if (isMeasured)
			{
				if (const auto log = ReadFile(statisticsLog))
				{
					report.statistics = cache->read(*log);
				}
			}
			return {};
		}
	}

	PackageNeeds CMakeSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		const auto preset = options.preset.empty() ? std::nullopt : ResolvePreset(project.root, options.preset);
		PackageNeeds needs{ .directory = EnvironmentState(project.state, options.environment),
			                .buildDirectory = BuildDirectory(project, options, options.components.generator),
			                .lockfile = project.root / "anpcx.lock",
			                .integration = ToolchainRequest{ .user = UserToolchain(project, options),
			                                                 .presetFile = PresetFile(project, options, preset),
			                                                 .preset = options.preset,
			                                                 .presets = PresetToolchains(project, options, preset),
			                                                 .definitions = options.definitions },
			                .declaredBuildType = preset ? preset->buildType : BuildType::Default };
		if (!options.preset.empty() && !preset)
		{
			needs.buildTypeProblem = "preset " + options.preset + " cannot be read";
		}
		else if (preset && !preset->customBuildType.empty())
		{
			needs.buildTypeProblem = "preset " + options.preset + " sets CMAKE_BUILD_TYPE=" + preset->customBuildType;
		}
		if (const auto defined = DefinedValue(options, "CMAKE_BUILD_TYPE"))
		{
			DeclareBuildType(needs, options, "CMAKE_BUILD_TYPE=" + *defined, ParseBuildType(*defined));
		}
		if (project.manifest)
		{
			needs.settings = project.manifest->providers;
		}
		if (project.IsGenerated() && project.manifest)
		{
			needs.standard = project.manifest->standard;
		}
		if ((project.dependencies == DependencyOwner::Anpcx) && project.manifest)
		{
			for (const auto& [name, version] : project.manifest->dependencies)
			{
				needs.requirements.push_back({ .name = name, .version = version });
			}
		}
		return needs;
	}

	Result<BuildResult> CMakeSystem::Build(const BuildRequest& request)
	{
		const auto* const source = ProjectOf(request.source);
		if (source == nullptr)
		{
			return Fail("CMake does not build single files", ErrorKind::NotImplemented);
		}
		const auto& project = *source;
		const auto& options = request.options;
		const auto cmake = Which("cmake");
		if (!cmake)
		{
			return Fail({ .message = "cmake not found on PATH", .code = "tool-not-found" });
		}
		const auto* const planned = std::get_if<RegisteredGenerator>(&request.generator);
		const auto generator = (planned != nullptr) ? std::string{ planned->name } : options.components.generator;
		Session session{ .project = project,
			             .options = options,
			             .request = request,
			             .cmake = *cmake,
			             .directory = BuildDirectory(project, options, generator),
			             .isOwned = options.buildDirectory.empty() };
		ANPCX_CHECK(PrepareDirectories(session));
		session.cache = ReadFile(session.directory / "CMakeCache.txt").value_or("");
		session.isUserConfigured =
		    !session.isOwned && !session.cache.empty() && !fs::exists(session.directory / "anpcx-configure.stamp");

		BuildResult report{ .buildDirectory = session.directory, .isUserConfigured = session.isUserConfigured };
		auto needs = DescribePackages(project, options);
		needs.isUserConfigured = session.isUserConfigured;
		if (session.isOwned && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(session.directory / EnvironmentRecord, options.identity));
			if (!fs::exists(session.directory / GeneratorFile))
			{
				ANPCX_CHECK(WriteFile(session.directory / GeneratorFile, generator));
			}
		}
		ANPCX_TRY(dependencies, request.packages(needs));
		if (options.isExplainOnly)
		{
			ANPCX_CHECK(Explain(session, dependencies, report));
			return report;
		}
		ANPCX_CHECK(Configure(session, dependencies, report));
		session.configuration = Configuration(session, dependencies.buildType);
		ANPCX_CHECK(Compile(session, report));
		report.configuration = session.configuration;
		return report;
	}

	Result<int> CMakeSystem::Test(const BuildResult& report, const BuildOptions& options, const std::span<const std::string> passthrough)
	{
		const auto ctest = Which("ctest");
		if (!ctest)
		{
			return Fail({ .message = "ctest not found on PATH", .code = "tool-not-found" });
		}
		std::vector<std::string> command{ ctest->string(), "--test-dir", report.buildDirectory.string(), "--output-on-failure" };
		if (!report.configuration.empty())
		{
			command.insert(command.end(), { "-C", report.configuration });
		}
		if (options.configuration.jobs != Jobs::Automatic)
		{
			command.insert(command.end(), { "-j", std::to_string(std::to_underlying(options.configuration.jobs)) });
		}
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<> CMakeSystem::Install(const BuildResult& report, const fs::path& prefix)
	{
		const auto cmake = Which("cmake");
		if (!cmake)
		{
			return Fail({ .message = "cmake not found on PATH", .code = "tool-not-found" });
		}
		std::vector<std::string> command{ cmake->string(), "--install", report.buildDirectory.string(), "--prefix",
			                              fs::absolute(prefix).string() };
		if (!report.configuration.empty())
		{
			command.insert(command.end(), { "--config", report.configuration });
		}
		ANPCX_TRY(code, Run({ .arguments = command }));
		if (code != 0)
		{
			return Fail("cmake --install failed", ErrorKind::Failed);
		}
		return {};
	}

	Result<fs::path> CMakeSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return anpcx::FindExecutable(report.buildDirectory, target, report.configuration);
	}

	void CMakeSystem::Inspect(const fs::path& root, ProjectFacts& facts)
	{
		InspectCMakeProject(root, facts);
	}
}
