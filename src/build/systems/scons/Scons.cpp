#include <build/systems/scons/Scons.h>

#include <build/Definition.h>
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

		bool HasAlias(const std::string& text, const std::string_view name)
		{
			return text.contains("Alias('" + std::string{ name } + "'") || text.contains("Alias(\"" + std::string{ name } + "\"");
		}
	}

	PackageNeeds SconsSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> SconsSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("SCons does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.buildDirectory.empty() || !options.preset.empty())
		{
			return Fail("an SConstruct decides where it builds; --build-dir and --preset do not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write an SConstruct for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto scons = Which("scons");
		if (!scons)
		{
			return Fail("an SCons project needs scons on PATH");
		}
		// Nothing of what SCons builds is anpcx's to wipe.
		BuildResult report{ .buildDirectory = project->root, .isUserConfigured = true };
		if ((options.configuration.buildType != BuildType::Default) && !options.configuration.isTypeInferred)
		{
			report.notes.emplace_back("SCons has no build type: --debug and --release do not change an SConstruct");
		}
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: scons decides what to rebuild from its own signatures");
			return report;
		}
		std::vector<std::string> command{ scons->string(), "-C", project->root.string(), "-j",
			                              std::to_string(JobCount(options.configuration.jobs)) };
		command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
		// A definition is one of the script's ARGUMENTS.
		command.insert(command.end(), options.definitions.begin(), options.definitions.end());
		if (!options.target.empty())
		{
			command.push_back(options.target);
		}
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .output = options.toolOutput }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		return report;
	}

	Result<int> SconsSystem::Test(const BuildResult& report, const BuildOptions& options, const std::span<const std::string> passthrough)
	{
		const auto text = ReadFile(report.buildDirectory / "SConstruct").value_or("");
		const auto* const target = HasAlias(text, "check") ? "check" : "test";
		if (!HasAlias(text, target))
		{
			return Fail("the SConstruct has no check or test alias");
		}
		std::vector<std::string> command{ "scons", "-C", report.buildDirectory.string(), target };
		// The test alias builds first, so it needs what the build was given.
		command.insert(command.end(), options.definitions.begin(), options.definitions.end());
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> SconsSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return FindProgram(report.buildDirectory, target, "SCons does not list its programs; name the built file with --target, or leave only one");
	}
}
