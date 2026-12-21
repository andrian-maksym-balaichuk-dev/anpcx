#include <build/systems/qmake/Qmake.h>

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

		constexpr std::string_view Stamp = "anpcx-configure.stamp";

		// The one named after the directory, or else the only one, as `qmake` without a file chooses.
		Result<fs::path> ProjectFile(const fs::path& root)
		{
			std::vector<fs::path> found;
			std::error_code error;
			for (fs::directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().extension() == ".pro")
				{
					if (it->path().stem() == root.filename())
					{
						return it->path();
					}
					found.push_back(it->path());
				}
			}
			if (found.size() != 1)
			{
				return Fail("there are several .pro files; name one of them " + root.filename().string() + ".pro");
			}
			return found.front();
		}

		std::string Joined(const std::vector<std::string>& words)
		{
			std::string text;
			for (const auto& word : words) { text += " " + word; }
			return text;
		}

		std::vector<std::string>
		QmakeCommand(const fs::path& qmake, const fs::path& file, const fs::path& directory, const PackageEnvironment& dependencies, const BuildOptions& options)
		{
			std::vector<std::string> command{ qmake.string(), "-o", (directory / "Makefile").string(), file.string() };
			if (options.configuration.buildType == BuildType::Debug)
			{
				command.emplace_back("CONFIG+=debug");
			}
			else if (options.configuration.buildType != BuildType::Default)
			{
				command.emplace_back("CONFIG+=release");
			}
			command.insert(command.end(), options.systemArguments.begin(), options.systemArguments.end());
			command.insert(command.end(), options.definitions.begin(), options.definitions.end());
			// Set after the project file is read, so that it cannot overwrite them.
			std::vector<std::string> after;
			if (const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration))
			{
				if (!flags->compile.empty())
				{
					after.push_back("QMAKE_CFLAGS+=" + Joined(flags->compile));
					after.push_back("QMAKE_CXXFLAGS+=" + Joined(flags->compile));
				}
				if (!flags->link.empty())
				{
					after.push_back("LIBS+=" + Joined(flags->link));
				}
			}
			if (!options.components.cache.empty())
			{
				after.push_back("QMAKE_CC=" + options.components.cache + " $$QMAKE_CC");
				after.push_back("QMAKE_CXX=" + options.components.cache + " $$QMAKE_CXX");
			}
			if (!after.empty())
			{
				command.emplace_back("-after");
				command.insert(command.end(), after.begin(), after.end());
			}
			return command;
		}

		// make does not notice changed flags, so what the old ones built is removed.
		Result<int> Configure(const std::vector<std::string>& command, const fs::path& directory, const BuildOptions& options)
		{
			const auto stamp = Joined(command);
			const auto before = ReadFile(directory / Stamp);
			if (before && (*before != stamp))
			{
				ANPCX_TRY(
				    cleaned, Run({ .arguments = { "make", "-C", directory.string(), "distclean" }, .output = options.toolOutput }));
				if (cleaned != 0)
				{
					return cleaned;
				}
			}
			std::error_code error;
			fs::create_directories(directory, error);
			const auto code = Run({ .arguments = command, .output = options.toolOutput });
			if (code && (*code == 0))
			{
				ANPCX_CHECK(WriteFile(directory / Stamp, stamp));
			}
			return code;
		}
	}

	PackageNeeds QmakeSystem::DescribePackages(const Project& project, const BuildOptions& options)
	{
		return FlagNeeds(project, options);
	}

	Result<BuildResult> QmakeSystem::Build(const BuildRequest& request)
	{
		const auto* const project = ProjectOf(request.source);
		if (project == nullptr)
		{
			return Fail("qmake does not build single files", ErrorKind::NotImplemented);
		}
		const auto& options = request.options;
		if (!options.preset.empty())
		{
			return Fail("qmake has no presets; --preset does not apply to it", ErrorKind::Usage);
		}
		if (project->IsGenerated())
		{
			return Fail("anpcx does not write a .pro file for an anpcx.toml project", ErrorKind::NotImplemented);
		}
		auto qmake = Which("qmake");
		if (!qmake)
		{
			qmake = Which("qmake6");
		}
		if (!qmake || !Which("make"))
		{
			return Fail("a qmake project needs qmake and make on PATH");
		}
		ANPCX_TRY(file, ProjectFile(project->root));
		const std::string type{ ToString(options.configuration.buildType) };
		BuildResult report{ .buildDirectory = options.buildDirectory.empty() ? project->state / "build" /
			                        ("qmake-" + (type.empty() ? std::string{ "default" } : type) + options.environment) :
			                                                                   fs::absolute(options.buildDirectory) };
		// A Makefile anpcx did not make is the user's: built as it is.
		report.isUserConfigured = !options.buildDirectory.empty() && fs::exists(report.buildDirectory / "Makefile") &&
		    !fs::exists(report.buildDirectory / Stamp);
		if (options.buildDirectory.empty() && !options.isExplainOnly)
		{
			ANPCX_CHECK(WriteFile(report.buildDirectory / EnvironmentRecord, options.identity));
		}
		ANPCX_TRY(dependencies, request.packages(DescribePackages(*project, options)));
		if (options.isExplainOnly)
		{
			report.reasons.emplace_back("build: qmake writes the Makefile again and make decides what to rebuild");
			return report;
		}
		const auto failed = Error{ .message = "build failed", .kind = ErrorKind::Failed, .code = "build-failed" };
		auto start = Clock::now();
		if (!report.isUserConfigured)
		{
			ANPCX_TRY(
			    configured,
			    Configure(QmakeCommand(*qmake, file, report.buildDirectory, dependencies, options), report.buildDirectory, options));
			report.configureTime = Clock::now() - start;
			report.configure = ConfigureStatus::Performed;
			if (configured != 0)
			{
				return Fail(failed);
			}
		}
		std::vector<std::string> make{ "make", "-C", report.buildDirectory.string(), "-j",
			                           std::to_string(JobCount(options.configuration.jobs)) };
		if (!options.target.empty())
		{
			make.push_back(options.target);
		}
		start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = make, .output = options.toolOutput }));
		report.buildTime = Clock::now() - start;
		if (code != 0)
		{
			return Fail(failed);
		}
		return report;
	}

	Result<int> QmakeSystem::Test(const BuildResult& report, const BuildOptions& /*options*/, const std::span<const std::string> passthrough)
	{
		// Every Makefile of qmake has `check`; without `CONFIG += testcase` it does nothing and would pass.
		if (ReadFile(report.buildDirectory / "Makefile").value_or("").contains("\ncheck: first\n\n"))
		{
			return Fail("the project has no tests: add `CONFIG += testcase` to the .pro file of a test program");
		}
		std::vector<std::string> command{ "make", "-C", report.buildDirectory.string(), "check" };
		command.insert(command.end(), passthrough.begin(), passthrough.end());
		std::fflush(stdout); // NOLINT(cert-err33-c): nothing to do if stdout is gone
		ANPCX_TRY(code, Run({ .arguments = command }));
		return (code == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}

	// An application is a bundle on macOS unless its project says otherwise.
	Result<fs::path> QmakeSystem::FindExecutable(const BuildResult& report, const std::string& target)
	{
		std::error_code error;
		for (fs::directory_iterator it{ report.buildDirectory, error }, end; !error && (it != end); it.increment(error))
		{
			const auto name = it->path().stem().string();
			const auto inside = it->path() / "Contents" / "MacOS";
			if ((it->path().extension() == ".app") && (target.empty() || (target == name)) && fs::is_regular_file(inside / name))
			{
				return inside / name;
			}
		}
		return FindProgram(report.buildDirectory, target, "qmake does not list its programs; name the built file with --target, or leave only one");
	}
}
