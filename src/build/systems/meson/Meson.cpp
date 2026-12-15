#include <build/systems/meson/Meson.h>
#include <build/systems/meson/Project.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <core/Hash.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <registry/Registry.h>

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cstdio>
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

		constexpr std::array BuildTypes{ std::pair{ BuildType::Debug, std::string_view{ "debug" } },
			                             std::pair{ BuildType::Release, std::string_view{ "release" } },
			                             std::pair{ BuildType::RelWithDebInfo, std::string_view{ "debugoptimized" } },
			                             std::pair{ BuildType::MinSizeRel, std::string_view{ "minsize" } } };

		std::string MesonName(const BuildType type)
		{
			const auto* const found = std::ranges::find(BuildTypes, type, &std::pair<BuildType, std::string_view>::first);
			return std::string{ (found == BuildTypes.end()) ? std::string_view{} : found->second };
		}

		// `Default` for "plain", "custom" and what Meson does not know either.
		BuildType ParseMesonName(const std::string_view name)
		{
			const auto* const found = std::ranges::find(BuildTypes, name, &std::pair<BuildType, std::string_view>::second);
			return (found == BuildTypes.end()) ? BuildType::Default : found->first;
		}

		std::string ConfiguredType(const fs::path& directory)
		{
			const auto options =
			    nlohmann::json::parse(ReadFile(directory / "meson-info/intro-buildoptions.json").value_or(""), nullptr, false);
			for (const auto& option : options.is_array() ? options : nlohmann::json::array())
			{
				if (option.is_object() && (option.value("name", "") == "buildtype"))
				{
					return option.value("value", "");
				}
			}
			return {};
		}

		// A directory the user configured keeps its build type unless the user asks for another one.
		bool IsTypePassed(const BuildOptions& options, const BuildResult& report)
		{
			const auto& [type, isInferred, jobs] = options.configuration;
			if ((type == BuildType::Default) || DefinedValue(options, "buildtype")) // Meson refuses to be told twice
			{
				return false;
			}
			return !report.isUserConfigured || (!isInferred && (ConfiguredType(report.buildDirectory) != MesonName(type)));
		}

		std::vector<std::string> SetupArguments(const BuildOptions& options, const MachineFile& native, const BuildResult& report)
		{
			std::vector<std::string> arguments;
			if (IsTypePassed(options, report))
			{
				arguments.push_back("--buildtype=" + MesonName(options.configuration.buildType));
			}
			if (!native.path.empty())
			{
				// Beside the user's own cross file, a provider's file has to describe the host machine too.
				const auto isCross = (native.kind == MachineKind::Cross) ||
				    std::ranges::any_of(options.systemArguments, [](const std::string& argument) { return argument.starts_with("--cross-file"); });
				const auto* const option = isCross ? "--cross-file" : "--native-file";
				arguments.insert(arguments.end(), { option, native.path.string() });
			}
			for (const auto& definition : options.definitions) { arguments.push_back("-D" + definition); }
			arguments.insert(arguments.end(), options.systemArguments.begin(), options.systemArguments.end());
			return arguments;
		}

		// Meson re-runs itself when a meson.build changes; this covers what anpcx passes in.
		std::string SetupStamp(const fs::path& meson, const std::vector<std::string>& arguments, const fs::path& native)
		{
			auto inputs = FileStamp(meson);
			for (const auto& argument : arguments) { inputs += '\0' + argument; }
			for (const auto* const name : { "CC", "CXX", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "PKG_CONFIG_PATH",
			                                "SDKROOT", "DEVELOPER_DIR", "MACOSX_DEPLOYMENT_TARGET" })
			{
				inputs += '\0' + GetEnvironment(name);
			}
			if (!native.empty())
			{
				inputs += ReadFile(native).value_or("");
			}
			return Sha256(inputs);
		}

		Result<> Setup(const fs::path& sources, const BuildOptions& options, const fs::path& meson, const MachineFile& native, BuildResult& report)
		{
			const auto& directory = report.buildDirectory;
			const auto isConfigured = fs::exists(directory / "build.ninja");
			const auto isOwned = options.buildDirectory.empty();
			if (report.isUserConfigured && options.definitions.empty() && !IsTypePassed(options, report))
			{
				return {};
			}
			const auto arguments = SetupArguments(options, native, report);
			const auto stamp = SetupStamp(meson, arguments, native.path) + options.components.cache;
			const auto stampFile = directory / "anpcx-configure.stamp";
			if (isConfigured && !report.isUserConfigured && (ReadFile(stampFile) == stamp))
			{
				return {};
			}
			std::vector<std::string> command{ meson.string(), "setup", directory.string(), sources.string() };
			command.insert(command.end(), arguments.begin(), arguments.end());
			if (isConfigured)
			{
				command.emplace_back(isOwned ? "--wipe" : "--reconfigure");
			}
			// An empty stamp still says that anpcx configures this directory.
			std::error_code error;
			if (isOwned)
			{
				fs::remove(stampFile, error);
			}
			else if (!report.isUserConfigured)
			{
				fs::create_directories(directory, error);
				ANPCX_CHECK(WriteFile(stampFile, ""));
			}
			const auto start = Clock::now();
			Environment environment;
			if (!options.components.cache.empty())
			{
				for (const auto& [key, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
				{
					const auto compiler = GetEnvironment(key);
					environment[key] = options.components.cache + " " + (compiler.empty() ? fallback : compiler);
				}
			}
			ANPCX_TRY(code, Run({ .arguments = command, .environment = environment, .output = options.toolOutput }));
			if (code != 0)
			{
				return Fail("meson setup failed", ErrorKind::Failed);
			}
			report.configureTime = SecondsSince(start);
			report.configure = ConfigureStatus::Performed;
			return report.isUserConfigured ? Result<>{} : WriteFile(stampFile, stamp);
		}
	}

	namespace
	{
		// What a setup and a build would redo. Writes nothing into the build directory.
		Result<> Explain(
		    const fs::path& meson, const BuildOptions& options, const MachineFile& native, const fs::path& ninja, BuildResult& report)
		{
			const auto& directory = report.buildDirectory;
			if (!fs::exists(directory / "build.ninja"))
			{
				report.reasons.emplace_back("configure: the build directory has not been configured");
				return {};
			}
			const auto stamp = SetupStamp(meson, SetupArguments(options, native, report), native.path);
			if (!report.isUserConfigured && (ReadFile(directory / "anpcx-configure.stamp") != stamp))
			{
				report.reasons.emplace_back("configure: what anpcx passes to Meson changed");
				return {};
			}
			report.reasons.emplace_back("configure: nothing anpcx controls changed; Ninja's own reasons follow");
			// Ninja prints them on stderr.
			ANPCX_TRY(code, Run({ .arguments = { ninja.string(), "-C", directory.string(), "-n", "-d", "explain" }, .output = OutputRouting::Stderr }));
			static_cast<void>(code);
			return {};
		}
	}

	PackageNeeds MesonSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		PackageNeeds needs{ .directory = EnvironmentState(project.state, options.environment),
			                .lockfile = project.root / "anpcx.lock",
			                .integration = MachineFileRequest{} };
		if (project.manifest)
		{
			needs.settings = project.manifest->providers;
		}
		if ((project.dependencies == DependencyOwner::Anpcx) && project.manifest)
		{
			for (const auto& [name, version] : project.manifest->dependencies)
			{
				needs.requirements.push_back({ .name = name, .version = version });
			}
		}
		if (const auto defined = DefinedValue(options, "buildtype"))
		{
			DeclareBuildType(needs, options, "buildtype=" + *defined, ParseMesonName(*defined));
		}
		return needs;
	}

	namespace
	{
		fs::path BuildDirectory(const Project& project, const BuildOptions& options)
		{
			if (!options.buildDirectory.empty())
			{
				return fs::absolute(options.buildDirectory);
			}
			const std::string type{ ToString(options.configuration.buildType) };
			return project.state / "build" / ("meson-" + (type.empty() ? std::string{ "default" } : type) + options.environment);
		}

		// Meson picks up the compiler cache by itself, so one that is switched off is told so.
		Environment CacheEnvironment(const BuildRequest& request)
		{
			Environment environment;
			for (const auto& cache : request.caches)
			{
				if ((request.cache.policy == CachePolicy::Disabled) && !cache.disableVariable.empty())
				{
					environment[std::string{ cache.disableVariable }] = "1";
				}
			}
			return environment;
		}
	}

	Result<BuildResult> MesonSystem::Build(const BuildRequest& request)
	{
		const auto* const source = ProjectOf(request.source);
		if (source == nullptr)
		{
			return Fail("Meson does not build single files", ErrorKind::NotImplemented);
		}
		const auto& project = *source;
		const auto& options = request.options;
		const auto meson = Which("meson");
		const auto* const planned = std::get_if<RegisteredGenerator>(&request.generator);
		if (!meson || (planned == nullptr))
		{
			return Fail("a Meson project needs meson and ninja on PATH");
		}
		BuildResult report{ .buildDirectory = BuildDirectory(project, options) };

		report.isUserConfigured = !options.buildDirectory.empty() && fs::exists(report.buildDirectory / "build.ninja") &&
		    !fs::exists(report.buildDirectory / "anpcx-configure.stamp");
		if (options.buildDirectory.empty() && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		auto needs = DescribePackages(project, options);
		needs.isUserConfigured = report.isUserConfigured;
		ANPCX_TRY(dependencies, request.packages(needs));
		const auto* const integration = std::get_if<MachineFile>(&dependencies.integration);
		auto sources = project.root;
		if (project.IsGenerated())
		{
			ANPCX_TRY(generated, GenerateMesonBuild(project, "meson-source" + options.environment));
			sources = std::move(generated);
		}
		const auto machine = (integration != nullptr) ? *integration : MachineFile{};
		if (options.isExplainOnly)
		{
			ANPCX_CHECK(Explain(*meson, options, machine, planned->program, report));
			return report;
		}
		ANPCX_CHECK(Setup(sources, options, *meson, machine, report));

		auto environment = CacheEnvironment(request);
		ANPCX_CHECK(CheckHeaders(request, planned->entry, report.buildDirectory, environment));
		const auto& ninja = *planned->entry;
		// Ninja knows a program by its file name, which on Windows has a suffix.
		auto target = options.target;
		if (!target.empty() && FindExecutable(report, target))
		{
			target += ExecutableSuffix;
		}
		const auto stepLog = report.buildDirectory / ninja.log;
		const auto mark = MarkEnd(stepLog);
		const auto start = Clock::now();
		ANPCX_TRY(
		    code,
		    Run({ .arguments = ninja.command(
		              { .program = planned->program.string(),
		                .directory = report.buildDirectory,
		                .jobs = options.configuration.jobs,
		                .target = target }),
		          .environment = environment,
		          .output = options.toolOutput }));
		report.buildTime = SecondsSince(start);
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		if (const auto appended = ReadAppended(stepLog, mark))
		{
			report.steps = ninja.steps("", *appended);
		}
		else if (const auto before = ReadMarked(mark))
		{
			report.steps = ninja.steps(*before, ReadFile(stepLog).value_or(""));
		}
		return report;
	}

	Result<int> MesonSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		std::vector<std::string> command{ "meson",        "test",
			                              "-C",           report.buildDirectory.string(),
			                              "--no-rebuild", "--print-errorlogs" };
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	// Meson writes its target list at setup; no process is needed to read it.
	Result<fs::path> MesonSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		const auto text = ReadFile(report.buildDirectory / "meson-info/intro-targets.json").value_or("");
		const auto targets = nlohmann::json::parse(text, nullptr, false);
		Executables executables;
		if (!targets.is_discarded())
		{
			for (const auto& entry : targets)
			{
				if (entry.value("type", "") == "executable")
				{
					executables[entry.value("name", "")] = entry.at("filename").at(0).get<std::string>();
				}
			}
		}
		return ChooseExecutable(executables, target);
	}

	void MesonSystem::Inspect(const fs::path& root, ProjectFacts& facts)
	{
		std::error_code error;
		for (fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
		{
			if (fs::exists(it->path() / "meson-info", error))
			{
				facts.buildDirectories.push_back(it->path().filename().string());
			}
		}
	}

	// The prefix is an option of the build directory, so it is set there before Meson installs.
	Result<> MesonSystem::Install(const BuildResult& report, const fs::path& prefix)
	{
		if (report.isUserConfigured)
		{
			return Fail("this build directory is yours; `anpcx meson install -C " + report.buildDirectory.string() + "` installs it");
		}
		const auto directory = report.buildDirectory.string();
		for (const auto& command :
		     { std::vector<std::string>{ "meson", "configure", directory, "--prefix=" + fs::absolute(prefix).string() },
		       // Not --no-rebuild: Meson would then install by the prefix it was set up with.
		       std::vector<std::string>{ "meson", "install", "-C", directory } })
		{
			ANPCX_TRY(code, Run({ .arguments = command }));
			if (code != 0)
			{
				return Fail("meson install failed", ErrorKind::Failed);
			}
		}
		return {};
	}
}
