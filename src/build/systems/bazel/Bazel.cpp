#include <build/systems/bazel/Bazel.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <build/Programs.h>
#include <platform/Process.h>

#include <chrono>
#include <cstdio>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		// bazelisk installs the launcher as `bazel` as well, on some systems only as `bazelisk`.
		std::optional<fs::path> Launcher()
		{
			auto bazel = Which("bazel");
			return bazel ? bazel : Which("bazelisk");
		}

		// What decides the output directory, so that `build`, `test` and `info` mean the same one.
		std::vector<std::string> SharedOptions(const PackageEnvironment& dependencies, const BuildOptions& options)
		{
			// No bazel-* links in the sources.
			std::vector<std::string> arguments{ "--symlink_prefix=/" };
			const auto type = options.configuration.buildType;
			if (type != BuildType::Default)
			{
				arguments.emplace_back((type == BuildType::Debug) ? "--compilation_mode=dbg" : "--compilation_mode=opt");
			}
			if (const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration))
			{
				for (const auto& flag : flags->compile) { arguments.push_back("--copt=" + flag); }
				for (const auto& flag : flags->link) { arguments.push_back("--linkopt=" + flag); }
			}
			for (const auto& definition : options.definitions) { arguments.push_back("--define=" + definition); }
			arguments.insert(arguments.end(), options.systemArguments.begin(), options.systemArguments.end());
			if (options.policies.network == NetworkPolicy::Offline)
			{
				arguments.emplace_back("--nofetch");
			}
			return arguments;
		}

		std::vector<std::string>
		BazelCommand(const fs::path& bazel, const std::string_view verb, const std::vector<std::string>& shared)
		{
			std::vector<std::string> command{ bazel.string(), std::string{ verb } };
			command.insert(command.end(), shared.begin(), shared.end());
			return command;
		}

		// Programs are below bazel-bin by package, beside directories of Bazel's own.
		Executables Programs(const fs::path& bin)
		{
			Executables found;
			for (const auto& name : ProgramsIn(bin)) { found[name] = bin / name; }
			std::error_code error;
			fs::recursive_directory_iterator it{ bin, error };
			for (const fs::recursive_directory_iterator end; !error && (it != end); it.increment(error))
			{
				if (!it->is_directory(error))
				{
					continue;
				}
				const auto name = it->path().filename().string();
				if (name.starts_with('.') || name.starts_with('_') || name.ends_with(".runfiles") || (name == "external"))
				{
					it.disable_recursion_pending();
					continue;
				}
				for (const auto& program : ProgramsIn(it->path())) { found[program] = it->path() / program; }
			}
			return found;
		}
	}

	PackageNeeds BazelSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> BazelSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Bazel does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.buildDirectory.empty() || !options.preset.empty())
		{
			return Fail("Bazel keeps its own output directory; --build-dir and --preset do not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write BUILD files for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto bazel = Launcher();
		if (!bazel)
		{
			return Fail("a Bazel project needs bazel or bazelisk on PATH");
		}
		// The output directory is Bazel's, not anpcx's to wipe.
		BuildResult report{ .buildDirectory = project->root, .sourceDirectory = project->root, .isUserConfigured = true };
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: bazel decides what to rebuild from its own action cache");
			return report;
		}
		report.testArguments = SharedOptions(dependencies, options);
		auto command = BazelCommand(*bazel, "build", report.testArguments);
		command.push_back("--jobs=" + std::to_string(JobCount(options.configuration.jobs)));
		command.push_back(options.target.empty() ? "//..." : options.target);
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .output = options.toolOutput, .directory = project->root }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		auto info = BazelCommand(*bazel, "info", report.testArguments);
		info.emplace_back("bazel-bin");
		std::string bin;
		ANPCX_TRY(listed, Run({ .arguments = info, .capture = &bin, .directory = project->root }));
		if (listed != 0)
		{
			return Fail("bazel did not say where it built");
		}
		report.buildDirectory = bin.substr(0, bin.find_last_not_of("\r\n") + 1);
		return report;
	}

	Result<int> BazelSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		const auto bazel = Launcher();
		if (!bazel)
		{
			return Fail("a Bazel project needs bazel or bazelisk on PATH");
		}
		auto command = BazelCommand(*bazel, "test", report.testArguments);
		command.emplace_back("//...");
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command, .directory = report.sourceDirectory }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> BazelSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return ChooseExecutable(Programs(report.buildDirectory), target);
	}
}
