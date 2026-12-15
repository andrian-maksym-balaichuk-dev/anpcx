#include <build/systems/ninja/Ninja.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <build/Programs.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <chrono>
#include <cstdio>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		constexpr std::string_view NoListing =
		    "Ninja does not list its programs; name the built file with --target, or leave only one in the project directory";

		bool HasTarget(const std::string& text, const std::string_view target)
		{
			const auto line = "build " + std::string{ target } + ":";
			return text.starts_with(line) || text.contains("\n" + line);
		}
	}

	PackageNeeds NinjaSystem::DescribePackages(const Project& project, const BuildOptions& options)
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

	Result<BuildResult> NinjaSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Ninja does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.buildDirectory.empty() || !options.preset.empty() || !options.definitions.empty())
		{
			return Fail("a build.ninja is built in its own directory; --build-dir, --preset and -D do not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write a build.ninja for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto* const planned = std::get_if<RegisteredGenerator>(&request.generator);
		if (planned == nullptr)
		{
			return Fail("a build.ninja needs ninja on PATH");
		}
		// Nothing of what Ninja builds is anpcx's to wipe.
		BuildResult report{ .buildDirectory = project->root, .isUserConfigured = true };
		if ((options.configuration.buildType != BuildType::Default) && !options.configuration.isTypeInferred)
		{
			report.notes.emplace_back("Ninja has no build type: --debug and --release do not change a build.ninja");
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: ninja decides what to rebuild from its own log");
			return report;
		}
		const auto& ninja = *planned->entry;
		auto command = ninja.command(
		    { .program = planned->program.string(), .directory = project->root, .jobs = options.configuration.jobs, .target = options.target });
		command.insert(command.begin() + 1, options.systemArguments.begin(), options.systemArguments.end());
		const auto stepLog = project->root / ninja.log;
		const auto mark = MarkEnd(stepLog);
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .environment = FlagEnvironment(dependencies, options), .output = options.toolOutput }));
		report.buildTime = Clock::now() - start;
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

	// `check` and `test` are the conventional names; which of them exists is in the file.
	Result<int> NinjaSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		const auto text = ReadFile(report.buildDirectory / "build.ninja").value_or("");
		const auto* const target = HasTarget(text, "check") ? "check" : "test";
		if (!HasTarget(text, target))
		{
			return Fail("build.ninja has no check or test target");
		}
		std::vector<std::string> command{ "ninja", "-C", report.buildDirectory.string(), target };
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> NinjaSystem::FindExecutable(const BuildResult& report, const std::string& target)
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
