#include <build/systems/msbuild/Msbuild.h>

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

		constexpr std::string_view Stamp = "anpcx-flags.stamp";

		// A solution, else a project; one only, because `msbuild` in a folder of several refuses to choose.
		Result<fs::path> ProjectFile(const fs::path& root)
		{
			for (const auto* const extension : { ".sln", ".slnx", ".vcxproj" })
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
					return Fail("there are several " + std::string{ extension } + " files; keep one, or name the project in its own folder");
				}
			}
			return Fail("there is no .sln or .vcxproj here");
		}

		// MSBuild knows only what the project says, so a build type is the name of one of its configurations.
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

		// cl reads CL and the linker _LINK_ from the environment: a project that lists no dependencies gets them there.
		Environment CompilerEnvironment(const PackageEnvironment& dependencies)
		{
			Environment environment;
			const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration);
			if (flags == nullptr)
			{
				return environment;
			}
			const auto join = [](const std::string& text, const std::string& word) {
				return text + (text.empty() ? "" : " ") + word;
			};
			auto compile = GetEnvironment("CL");
			for (const auto& word : flags->compile) { compile = join(compile, word); }
			auto link = GetEnvironment("_LINK_");
			for (const auto& word : flags->link)
			{
				// What pkg-config says in the compilers' words, in the linker's.
				if (word.starts_with("-L"))
				{
					link = join(link, "/LIBPATH:" + word.substr(2));
				}
				else if (word.starts_with("-l"))
				{
					link = join(link, word.substr(2) + ".lib");
				}
				else
				{
					link = join(link, word);
				}
			}
			environment["CL"] = compile;
			environment["_LINK_"] = link;
			return environment;
		}
	}

	PackageNeeds MsbuildSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> MsbuildSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("MSBuild does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.preset.empty())
		{
			return Fail("MSBuild has no presets; --preset does not apply to it", ErrorKind::Usage);
		}
		if (!options.components.cache.empty())
		{
			return Fail("MSBuild runs cl itself and cannot put a compiler cache before it; --compiler-cache does not apply", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write a .vcxproj for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const auto msbuild = Which("msbuild");
		if (!msbuild)
		{
			return Fail("an MSBuild project needs msbuild on PATH: use a Developer Command Prompt");
		}
		ANPCX_TRY(file, ProjectFile(project->root));
		const auto configuration = ConfigurationOf(options.configuration.buildType);
		BuildResult report{ .buildDirectory = options.buildDirectory.empty() ? project->state / "build" /
			                        ("msbuild-" + (configuration.empty() ? std::string{ "default" } : configuration) +
			                         options.environment) :
			                                                                   fs::absolute(options.buildDirectory) };
		if (options.buildDirectory.empty() && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: msbuild decides what to rebuild");
			return report;
		}
		// The environment's CL is not something msbuild's tracking sees change, so what it built is built again.
		const auto environment = CompilerEnvironment(dependencies);
		std::string flags;
		for (const auto& [name, value] : environment) { flags.append(name).append("=").append(value).append("\n"); }
		const auto isStale = ReadFile(report.buildDirectory / Stamp).value_or(flags) != flags;
		std::string out = report.buildDirectory.generic_string();
		out += '/';
		std::vector<std::string> command{ msbuild->string(), file.string(), "-nologo",
			                              "-m:" + std::to_string(JobCount(options.configuration.jobs)), "-p:OutDir=" + out };
		if (!configuration.empty())
		{
			command.push_back("-p:Configuration=" + configuration);
		}
		for (const auto& definition : options.definitions) { command.push_back("-p:" + definition); }
		command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
		if (!options.target.empty())
		{
			command.push_back("-t:" + options.target);
		}
		else if (isStale)
		{
			command.emplace_back("-t:Rebuild");
		}
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .environment = environment, .output = options.toolOutput }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail({ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" });
		}
		ANPCX_CHECK(WriteFile(report.buildDirectory / Stamp, flags));
		return report;
	}

	Result<int>
	MsbuildSystem::Test(const BuildResult& /*report*/, const BuildOptions& /*options*/, const std::span<const std::string> /*passthrough*/)
	{
		return Fail("MSBuild has no way to name tests; run the test program with `anpcx run --target`");
	}

	Result<fs::path> MsbuildSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return FindProgram(report.buildDirectory, target, "name the built file with --target, or leave only one");
	}
}
