#include <build/systems/xcode/Xcode.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <build/Programs.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <chrono>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		// A workspace over a project, because it is what holds the dependencies of the project.
		Result<fs::path> ProjectFile(const fs::path& root)
		{
			for (const auto* const extension : { ".xcworkspace", ".xcodeproj" })
			{
				std::vector<fs::path> found;
				std::error_code error;
				for (fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
				{
					if (it->path().extension() == extension)
					{
						found.push_back(it->path());
					}
				}
				if (found.size() == 1)
				{
					return found.front();
				}
				if (found.size() > 1)
				{
					return Fail("there are several " + std::string{ extension } + " here; keep one");
				}
			}
			return Fail("there is no .xcworkspace or .xcodeproj here");
		}

		std::string ConfigurationOf(const BuildType type)
		{
			switch (type)
			{
			case BuildType::Debug: return "Debug";
			case BuildType::Release:
			case BuildType::RelWithDebInfo:
			case BuildType::MinSizeRel: return "Release";
			case BuildType::Default: break;
			}
			return {};
		}

		// Build settings, which Xcode notices when they change.
		void AddFlagSettings(std::vector<std::string>& command, const PackageEnvironment& dependencies)
		{
			const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration);
			if (flags == nullptr)
			{
				return;
			}
			const auto words = [](const std::vector<std::string>& list) {
				std::string text{ "$(inherited)" };
				for (const auto& word : list) { text += " " + word; }
				return text;
			};
			if (!flags->compile.empty())
			{
				command.push_back("OTHER_CFLAGS=" + words(flags->compile));
				command.push_back("OTHER_CPLUSPLUSFLAGS=" + words(flags->compile));
			}
			if (!flags->link.empty())
			{
				command.push_back("OTHER_LDFLAGS=" + words(flags->link));
			}
		}

		// The programs are in a folder of the configuration's name, next to the folder of objects.
		fs::path ProductsOf(const fs::path& directory)
		{
			std::error_code error;
			for (fs::directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->is_directory() && (it->path().filename() != "obj") && !ProgramsIn(it->path()).empty())
				{
					return it->path();
				}
			}
			return directory;
		}
	}

	PackageNeeds XcodeSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> XcodeSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Xcode does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.preset.empty())
		{
			return Fail("Xcode has no presets; --preset does not apply to it", ErrorKind::Usage);
		}
		if (!options.components.cache.empty())
		{
			return Fail("xcodebuild runs the compiler itself and cannot put a compiler cache before it; --compiler-cache does not apply", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write an Xcode project for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto xcodebuild = Which("xcodebuild");
		if (!xcodebuild)
		{
			return Fail("an Xcode project needs xcodebuild on PATH: install Xcode");
		}
		ANPCX_TRY(file, ProjectFile(project->root));
		const auto configuration = ConfigurationOf(options.configuration.buildType);
		BuildResult report{ .buildDirectory = options.buildDirectory.empty() ? project->state / "build" /
			                        ("xcode-" + (configuration.empty() ? std::string{ "default" } : configuration) +
			                         options.environment) :
			                                                                   fs::absolute(options.buildDirectory) };
		if (options.buildDirectory.empty() && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: xcodebuild decides what to rebuild");
			return report;
		}
		const auto isWorkspace = file.extension() == ".xcworkspace";
		std::vector<std::string> command{ xcodebuild->string(), isWorkspace ? "-workspace" : "-project", file.string(),
			                              "-jobs", std::to_string(JobCount(options.configuration.jobs)) };
		if (!configuration.empty())
		{
			command.insert(command.end(), { "-configuration", configuration });
		}
		// A workspace builds schemes; a project, its targets.
		if (!options.target.empty())
		{
			command.insert(command.end(), { isWorkspace ? "-scheme" : "-target", options.target });
		}
		else if (isWorkspace)
		{
			return Fail("a workspace builds a scheme: name it with --target", ErrorKind::Usage);
		}
		command.push_back("SYMROOT=" + report.buildDirectory.string());
		command.push_back("OBJROOT=" + (report.buildDirectory / "obj").string());
		for (const auto& definition : options.definitions) { command.push_back(definition); }
		AddFlagSettings(command, dependencies);
		command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
		command.emplace_back("build");
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .output = options.toolOutput }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		return report;
	}

	Result<int> XcodeSystem::Test(const BuildResult& /*report*/, const BuildOptions& /*options*/, const std::span<const std::string> /*passthrough*/)
	{
		return Fail("anpcx does not run Xcode's tests; run `xcodebuild test` for the scheme");
	}

	Result<fs::path> XcodeSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return FindProgram(ProductsOf(report.buildDirectory), target, "name the built file with --target, or leave only one");
	}
}
