#include <build/systems/xmake/Xmake.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <build/Programs.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <chrono>
#include <cstdio>
#include <print>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		// Keeps Xmake's configuration out of the sources, and apart from the one the user made there.
		Environment ConfigEnvironment(const fs::path& buildDirectory)
		{
			return { { "XMAKE_CONFIGDIR", (buildDirectory / "xmake-config").string() } };
		}

		std::string Joined(const std::vector<std::string>& words)
		{
			std::string text;
			for (const auto& word : words) { text += (text.empty() ? "" : " ") + word; }
			return text;
		}

		std::string Mode(const BuildType type)
		{
			switch (type)
			{
			case BuildType::Debug: return "debug";
			case BuildType::Release: return "release";
			case BuildType::RelWithDebInfo: return "releasedbg";
			case BuildType::MinSizeRel: return "minsizerel";
			case BuildType::Default: break;
			}
			return {};
		}

		// `-c` forgets the last run, so that a flag taken away does not stay.
		std::vector<std::string>
		ConfigureCommand(const fs::path& xmake, const fs::path& root, const fs::path& buildDirectory, const PackageEnvironment& dependencies, const BuildRequest& request)
		{
			const auto& options = request.options;
			std::vector<std::string> command{ xmake.string(), "config",      "-c", "-y",
				                              "-P",           root.string(), "-o", buildDirectory.string() };
			if (const auto mode = Mode(options.configuration.buildType); !mode.empty())
			{
				command.insert(command.end(), { "-m", mode });
			}
			if (const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration))
			{
				if (!flags->compile.empty())
				{
					command.push_back("--cxflags=" + Joined(flags->compile));
				}
				if (!flags->link.empty())
				{
					command.push_back("--ldflags=" + Joined(flags->link));
				}
			}
			// Xmake caches objects by itself.
			if (request.cache.policy == CachePolicy::Disabled)
			{
				command.emplace_back("--ccache=n");
			}
			if (options.policies.network == NetworkPolicy::Offline)
			{
				command.emplace_back("--network=private");
			}
			command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
			// A definition is an option of the project, as `xmake config --name=value` sets it.
			for (const auto& definition : options.definitions) { command.push_back("--" + definition); }
			return command;
		}

		// The mode's directory is below the platform's, so programs are looked for in every one that is not hidden.
		Executables Programs(const fs::path& buildDirectory)
		{
			Executables found;
			std::error_code error;
			const auto add = [&](const fs::path& directory) {
				for (const auto& name : ProgramsIn(directory)) { found[name] = directory / name; }
			};
			fs::recursive_directory_iterator it{ buildDirectory, error };
			for (const fs::recursive_directory_iterator end; !error && (it != end); it.increment(error))
			{
				if (!it->is_directory(error))
				{
					continue;
				}
				const auto name = it->path().filename().string();
				if (name.starts_with('.') || (name == "xmake-config"))
				{
					it.disable_recursion_pending();
					continue;
				}
				add(it->path());
			}
			return found;
		}
	}

	PackageNeeds XmakeSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> XmakeSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Xmake does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.preset.empty())
		{
			return Fail("Xmake has no presets; --preset does not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write an xmake.lua for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto xmake = Which("xmake");
		if (!xmake)
		{
			return Fail("an Xmake project needs xmake on PATH");
		}
		const std::string type{ ToString(options.configuration.buildType) };
		BuildResult report{ .buildDirectory = options.buildDirectory.empty() ? project->state / "build" /
			                        ("xmake-" + (type.empty() ? std::string{ "default" } : type) + options.environment) :
			                                                                   fs::absolute(options.buildDirectory) };
		if (options.buildDirectory.empty() && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		report.sourceDirectory = project->root;
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: xmake decides what to rebuild from its own records");
			return report;
		}
		const auto environment = ConfigEnvironment(report.buildDirectory);
		// Xmake remembers the build directory relative to where it starts, so every run starts in the project.
		const auto failed = Error{ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" };
		auto start = Clock::now();
		ANPCX_TRY(
		    configured,
		    Run({ .arguments = ConfigureCommand(*xmake, project->root, report.buildDirectory, dependencies, request),
		          .environment = environment,
		          .output = options.toolOutput,
		          .directory = project->root }));
		report.configureTime = Clock::now() - start;
		report.configure = ConfigureStatus::Performed;
		if (configured != 0)
		{
			return Fail(failed);
		}
		std::vector<std::string> command{
			xmake->string(),        "build", "-P",
			project->root.string(), "-j",    std::to_string(JobCount(options.configuration.jobs))
		};
		if (!options.target.empty())
		{
			command.push_back(options.target);
		}
		start = Clock::now();
		ANPCX_TRY(
		    code,
		    Run({ .arguments = command, .environment = environment, .output = options.toolOutput, .directory = project->root }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail(failed);
		}
		return report;
	}

	Result<int> XmakeSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		std::vector<std::string> command{ "xmake", "test", "-P", report.sourceDirectory.string() };
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::string output;
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(
		    code,
		    Run({ .arguments = command,
		          .environment = ConfigEnvironment(report.buildDirectory),
		          .capture = &output,
		          .directory = report.sourceDirectory }));
		std::print("{}", output);
		// Xmake passes a project that has no tests.
		if ((code == 0) && output.contains("nothing to test"))
		{
			return Fail("the project has no tests: add `add_tests` to a target in xmake.lua");
		}
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> XmakeSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return ChooseExecutable(Programs(report.buildDirectory), target);
	}
}
