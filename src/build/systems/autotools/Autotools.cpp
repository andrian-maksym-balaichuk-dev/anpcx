#include <build/systems/autotools/Autotools.h>

#include <build/Definition.h>
#include <build/Programs.h>
#include <core/Hash.h>
#include <platform/Environment.h>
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

		constexpr std::string_view Stamp = "anpcx-configure.stamp";

		std::string Joined(std::string before, const std::vector<std::string>& words)
		{
			for (const auto& word : words) { before += (before.empty() ? "" : " ") + word; }
			return before;
		}

		// Variables are passed as arguments, which configure records and passes on to make.
		std::vector<std::string>
		ConfigureCommand(const fs::path& root, const fs::path& directory, const PackageEnvironment& dependencies, const BuildOptions& options)
		{
			// Relative, because autoconf refuses a source directory with a space in its path.
			std::vector<std::string> command{ (root / "configure").lexically_proximate(directory).string() };
			const auto type = options.configuration.buildType;
			if (type != BuildType::Default)
			{
				const auto* const flags = (type == BuildType::Debug) ? "-g -O0" : "-O2 -DNDEBUG";
				for (const auto* const name : { "CFLAGS", "CXXFLAGS" })
				{
					command.push_back(std::string{ name } + "=" + Joined(GetEnvironment(name), { flags }));
				}
			}
			if (const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration))
			{
				command.push_back("CPPFLAGS=" + Joined(GetEnvironment("CPPFLAGS"), flags->compile));
				command.push_back("LIBS=" + Joined(GetEnvironment("LIBS"), flags->link));
			}
			if (!options.components.cache.empty())
			{
				for (const auto& [name, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
				{
					const auto compiler = GetEnvironment(name);
					command.push_back(std::string{ name } + "=" + options.components.cache + " " + (compiler.empty() ? fallback : compiler));
				}
			}
			command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
			command.insert(command.end(), options.definitions.begin(), options.definitions.end());
			return command;
		}

		// configure lists the variables that change its result, those the project declares among them.
		std::vector<std::string> PreciousVariables(const std::string& script)
		{
			std::vector<std::string> names{ "PATH", "CONFIG_SITE" };
			constexpr std::string_view Start = "ac_precious_vars='";
			auto at = script.find(Start);
			if (at == std::string::npos)
			{
				return names;
			}
			std::istringstream list{ script.substr(at + Start.size(), script.find('\'', at + Start.size()) - at - Start.size()) };
			for (std::string name; list >> name;) { names.push_back(name); }
			return names;
		}

		std::string Fingerprint(const std::vector<std::string>& command, const std::string& script)
		{
			auto text = Joined({}, command) + "\n" + Sha256(script);
			for (const auto& name : PreciousVariables(script)) { text += "\n" + name + "=" + GetEnvironment(name); }
			return text;
		}

		Result<int> Make(const fs::path& directory, const std::vector<std::string>& arguments, const BuildOptions& options)
		{
			std::vector<std::string> command{ "make", "-C", directory.string() };
			command.insert(command.end(), arguments.begin(), arguments.end());
			return Run({ .arguments = command, .output = options.toolOutput });
		}

		Result<int>
		Configure(const fs::path& script, const std::vector<std::string>& command, const fs::path& directory, const BuildOptions& options)
		{
			const auto fingerprint = Fingerprint(command, ReadFile(script).value_or(""));
			const auto before = ReadFile(directory / Stamp);
			const auto isConfigured = fs::exists(directory / "Makefile");
			if (isConfigured && (before == fingerprint))
			{
				return 0;
			}
			// make does not notice changed flags, so what the old ones built is removed.
			if (isConfigured)
			{
				ANPCX_TRY(cleaned, Make(directory, { "distclean" }, options));
				if (cleaned != 0)
				{
					return cleaned;
				}
			}
			std::error_code error;
			fs::create_directories(directory, error);
			const auto code = Run({ .arguments = command, .output = options.toolOutput, .directory = directory });
			if (code && (*code == 0))
			{
				ANPCX_CHECK(WriteFile(directory / Stamp, fingerprint));
			}
			return code;
		}

		// A release archive ships `configure`; a checkout has to have it made, which writes into the sources.
		Result<> MakeConfigureScript(const fs::path& root, const BuildOptions& options, BuildResult& report)
		{
			if (fs::exists(root / "configure"))
			{
				return {};
			}
			const auto autoreconf = Which("autoreconf");
			if (!autoreconf)
			{
				return Fail("there is no configure script, and making one needs autoreconf on PATH");
			}
			report.notes.emplace_back("autoreconf -i wrote the configure script into the sources");
			ANPCX_TRY(code, Run({ .arguments = { autoreconf->string(), "-i", root.string() }, .output = options.toolOutput }));
			if (code != 0)
			{
				return Fail({ .message = "autoreconf failed", .kind = ErrorKind::Failed, .code = "build-failed" });
			}
			return {};
		}

		// The configure script when there is none, then configure itself.
		Result<int> PrepareBuild(const fs::path& root, const PackageEnvironment& dependencies, const BuildOptions& options, BuildResult& report)
		{
			const auto start = Clock::now();
			ANPCX_CHECK(MakeConfigureScript(root, options, report));
			const auto command = ConfigureCommand(root, report.buildDirectory, dependencies, options);
			ANPCX_TRY(code, Configure(root / "configure", command, report.buildDirectory, options));
			report.configureTime = Clock::now() - start;
			report.configure = ConfigureStatus::Performed;
			return code;
		}
	}

	PackageNeeds AutotoolsSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> AutotoolsSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("Autotools does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.preset.empty())
		{
			return Fail("Autotools has no presets; --preset does not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write a configure.ac for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		const std::string type{ ToString(options.configuration.buildType) };
		BuildResult report{ .buildDirectory = options.buildDirectory.empty() ? project->state / "build" /
			                        ("autotools-" + (type.empty() ? std::string{ "default" } : type) + options.environment) :
			                                                                   fs::absolute(options.buildDirectory) };
		// Configured by hand, beside the sources or in --build-dir: built as it is, never configured again or cleaned.
		if (options.buildDirectory.empty() && fs::exists(project->root / "config.status") && fs::exists(project->root / "Makefile"))
		{
			report.buildDirectory = project->root;
			report.isUserConfigured = true;
		}
		else if (!options.buildDirectory.empty())
		{
			report.isUserConfigured = fs::exists(report.buildDirectory / "Makefile") && !fs::exists(report.buildDirectory / Stamp);
		}
		if (options.buildDirectory.empty() && !report.isUserConfigured && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: configure runs when its arguments change; make decides what to rebuild");
			return report;
		}
		const auto failed = Error{ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" };
		if (!report.isUserConfigured)
		{
			ANPCX_TRY(configured, PrepareBuild(project->root, dependencies, options, report));
			if (configured != 0)
			{
				return Fail(failed);
			}
		}
		std::vector<std::string> arguments{ "-j", std::to_string(JobCount(options.configuration.jobs)) };
		if (!options.target.empty())
		{
			arguments.push_back(options.target);
		}
		const auto start = Clock::now();
		ANPCX_TRY(code, Make(report.buildDirectory, arguments, options));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail(failed);
		}
		return report;
	}

	Result<int> AutotoolsSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		std::vector<std::string> command{ "make", "-C", report.buildDirectory.string(), "check" };
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	Result<fs::path> AutotoolsSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		return FindProgram(report.buildDirectory, target, "Autotools does not list its programs; name the built file with --target, or leave only one");
	}
}
