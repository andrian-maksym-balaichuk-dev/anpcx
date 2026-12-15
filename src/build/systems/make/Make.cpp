#include <build/systems/make/Make.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <build/Programs.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <thread>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		// Make builds where its Makefile says, which anpcx does not know; the project directory is the only place it looks.
		constexpr std::string_view NoListing =
		    "make does not list its programs; name the built file with --target, or leave only one in the project directory";

		// What the project's own Makefile names, for the one command that cannot be guessed.
		std::string MakefileText(const fs::path& root)
		{
			for (const auto* const name : { "GNUmakefile", "makefile", "Makefile" })
			{
				if (const auto text = ReadFile(root / name))
				{
					return *text;
				}
			}
			return {};
		}

		bool HasTarget(const std::string& text, const std::string_view target)
		{
			const auto line = std::string{ target } + ":";
			return text.starts_with(line) || text.contains("\n" + line);
		}

		std::vector<std::string> MakeCommand(const fs::path& make, const fs::path& root, const BuildOptions& options)
		{
			const auto jobs = (options.configuration.jobs == Jobs::Automatic) ?
			    static_cast<unsigned>(std::max(1U, std::thread::hardware_concurrency())) :
			    static_cast<unsigned>(std::to_underlying(options.configuration.jobs));
			std::vector<std::string> command{ make.string(), "-C", root.string(), "-j", std::to_string(jobs) };
			command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
			// A definition is a variable of the Makefile, as `make NAME=value` sets it.
			for (const auto& definition : options.definitions) { command.push_back(definition); }
			if (!options.target.empty())
			{
				command.push_back(options.target);
			}
			return command;
		}
	}

	PackageNeeds MakeSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		PackageNeeds needs{ .directory = EnvironmentState(project.state, options.environment),
			                .lockfile = project.root / "anpcx.lock",
			                .integration = CompilerFlagsRequest{} };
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
		return needs;
	}

	Result<BuildResult> MakeSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Make does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.buildDirectory.empty() || !options.preset.empty())
		{
			return Fail("make builds in the project directory; --build-dir and --preset do not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write a Makefile for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto make = Which("make");
		if (!make)
		{
			return Fail("a Makefile project needs make on PATH");
		}
		// Nothing of what make builds is anpcx's to wipe.
		BuildResult report{ .buildDirectory = project->root, .isUserConfigured = true };
		if (options.configuration.buildType != BuildType::Default && !options.configuration.isTypeInferred)
		{
			report.notes.emplace_back("make has no build type: --debug and --release do not change a Makefile");
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: make decides what to rebuild from its own rules");
			return report;
		}
		const auto environment = FlagEnvironment(dependencies, request.options);
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = MakeCommand(*make, project->root, options), .environment = environment, .output = options.toolOutput }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		return report;
	}

	// `check` and `test` are the conventional names; which of them exists is in the Makefile.
	Result<int> MakeSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		const auto text = MakefileText(report.buildDirectory);
		const auto* const target = HasTarget(text, "check") ? "check" : "test";
		if (!HasTarget(text, target))
		{
			return Fail("the Makefile has no check or test target");
		}
		std::vector<std::string> command{ "make", "-C", report.buildDirectory.string(), target };
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> MakeSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		if (!target.empty())
		{
			for (const auto* const suffix : { "", ".exe" })
			{
				auto file = report.buildDirectory / (target + suffix);
				if (fs::is_regular_file(file))
				{
					return file;
				}
			}
			return Fail("no program " + target + " in " + report.buildDirectory.string() + " (" + std::string{ NoListing } + ")");
		}
		Executables executables;
		for (const auto& name : ProgramsIn(report.buildDirectory)) { executables[name] = report.buildDirectory / name; }
		return ChooseExecutable(executables, target);
	}
}
