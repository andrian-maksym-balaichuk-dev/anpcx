#include <build/systems/buck2/Buck2.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <build/Programs.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <chrono>
#include <cstdio>
#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		// `-c section.key=value` overrides .buckconfig for this build alone.
		std::vector<std::string> SharedOptions(const BuildOptions& options, const PackageEnvironment& dependencies)
		{
			std::vector<std::string> arguments;
			for (const auto& definition : options.definitions)
			{
				arguments.insert(arguments.end(), { "-c", definition });
			}
			// What the prelude's C++ toolchain reads; Buck2 does not keep local actions from using absolute paths.
			if (const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration))
			{
				const auto joined = [](const std::vector<std::string>& words) {
					std::string text;
					for (const auto& word : words) { text += (text.empty() ? "" : " ") + word; }
					return text;
				};
				if (!flags->compile.empty())
				{
					arguments.insert(arguments.end(), { "-c", "cxx.cppflags=" + joined(flags->compile) });
				}
				if (!flags->link.empty())
				{
					arguments.insert(arguments.end(), { "-c", "cxx.ldflags=" + joined(flags->link) });
				}
			}
			arguments.insert(arguments.end(), options.systemArguments.begin(), options.systemArguments.end());
			return arguments;
		}

		// A program is one target; `--out` of several would be a choice made for the user.
		Result<std::string> TargetOf(const fs::path& buck2, const fs::path& root, const BuildOptions& options)
		{
			if (!options.target.empty())
			{
				return options.target;
			}
			std::string listed;
			ANPCX_TRY(code, Run({ .arguments = { buck2.string(), "targets", "//..." }, .capture = &listed, .directory = root }));
			std::vector<std::string> targets;
			std::istringstream lines{ listed };
			for (std::string line; std::getline(lines, line);)
			{
				if (!line.empty())
				{
					targets.push_back(line);
				}
			}
			if ((code != 0) || (targets.size() != 1))
			{
				return Fail("name the target to build with --target: Buck2 builds one at a time here");
			}
			return targets.front();
		}

		// The file `--out` writes is named after the target: "//app:main" is "main".
		std::string NameOf(const std::string& target)
		{
			const auto at = target.find_last_of(":/");
			return (at == std::string::npos) ? target : target.substr(at + 1);
		}
	}

	PackageNeeds Buck2System::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> Buck2System::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Buck2 does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.preset.empty())
		{
			return Fail("Buck2 has no presets; --preset does not apply to it", ErrorKind::Usage);
		}
		if (!options.components.cache.empty())
		{
			return Fail("Buck2 has a cache of its own; --compiler-cache does not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write BUCK files for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto buck2 = Which("buck2");
		if (!buck2)
		{
			return Fail("a Buck2 project needs buck2 on PATH");
		}
		BuildResult report{ .buildDirectory = options.buildDirectory.empty() ?
			                    project->state / "build" / ("buck2" + options.environment) :
			                    fs::absolute(options.buildDirectory),
			                .sourceDirectory = project->root };
		if ((options.configuration.buildType != BuildType::Default) && !options.configuration.isTypeInferred)
		{
			report.notes.emplace_back("Buck2 has no build type of its own: choose a mode with --system-arg @mode/<name>, or set a -D");
		}
		if (options.buildDirectory.empty() && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: buck2 decides what to rebuild from its own action cache");
			return report;
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		ANPCX_TRY(target, TargetOf(*buck2, project->root, options));
		report.testArguments = SharedOptions(options, dependencies);
		std::vector<std::string> command{ buck2->string(),
			                              "build",
			                              target,
			                              "--out",
			                              (report.buildDirectory / NameOf(target)).string(),
			                              "--num-threads",
			                              std::to_string(JobCount(options.configuration.jobs)) };
		command.insert(command.end(), report.testArguments.begin(), report.testArguments.end());
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .output = options.toolOutput, .directory = project->root }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		return report;
	}

	Result<int> Buck2System::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		const auto buck2 = Which("buck2");
		if (!buck2)
		{
			return Fail("a Buck2 project needs buck2 on PATH");
		}
		std::vector<std::string> command{ buck2->string(), "test", "//..." };
		command.insert(command.end(), report.testArguments.begin(), report.testArguments.end());
		if (!passthrough.empty())
		{
			command.emplace_back("--");
			command.insert(command.end(), passthrough.begin(), passthrough.end());
		}
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command, .directory = report.sourceDirectory }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> Buck2System::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return FindProgram(report.buildDirectory, target.empty() ? target : NameOf(target), "name the built file with --target");
	}
}
