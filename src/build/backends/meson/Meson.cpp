#include <build/backends/meson/Meson.h>

#include <core/Hash.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <chrono>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Clock = std::chrono::steady_clock;

		double SecondsSince(const Clock::time_point start)
		{
			return std::chrono::duration<double>{ Clock::now() - start }.count();
		}

		std::vector<std::string> SetupArguments(const Project& project, const BuildOptions& options, const fs::path& native)
		{
			std::vector<std::string> arguments;
			if (const auto config = ConfigName(project, options); !config.empty())
			{
				arguments.push_back(std::string{ "--buildtype=" } + ((config == "Release") ? "release" : "debug"));
			}
			if (!native.empty())
			{
				const auto isCross = native.filename() == "conan_meson_cross.ini";
				arguments.insert(arguments.end(), { isCross ? "--cross-file" : "--native-file", native.string() });
			}
			for (const auto& definition : options.definitions) { arguments.push_back("-D" + definition); }
			return arguments;
		}

		// Meson re-runs itself when a meson.build changes; this covers what anpcx passes in.
		std::string SetupStamp(const fs::path& meson, const std::vector<std::string>& arguments, const fs::path& native)
		{
			auto inputs = FileStamp(meson);
			for (const auto& argument : arguments) { inputs += '\0' + argument; }
			for (const auto* const name : { "CC", "CXX", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "PKG_CONFIG_PATH",
			                                "SDKROOT", "DEVELOPER_DIR", "MACOSX_DEPLOYMENT_TARGET" })
			{
				inputs += '\0' + GetEnvironment(name);
			}
			if (!native.empty())
			{
				inputs += ReadFile(native).value_or("");
			}
			return Sha256(inputs);
		}

		Result<> Setup(const Project& project, const BuildOptions& options, const fs::path& meson, const fs::path& native, Report& report)
		{
			const auto& directory = report.buildDirectory;
			const auto isConfigured = fs::exists(directory / "build.ninja");
			const auto isOwned = options.buildDirectory.empty();
			if (!isOwned && isConfigured && options.definitions.empty())
			{
				return {};
			}
			const auto arguments = SetupArguments(project, options, native);
			const auto stamp = SetupStamp(meson, arguments, native);
			const auto stampFile = directory / "anpcx-configure.stamp";
			if (isOwned && isConfigured && (ReadFile(stampFile) == stamp))
			{
				return {};
			}
			std::vector<std::string> command{ meson.string(), "setup", directory.string(), project.root.string() };
			command.insert(command.end(), arguments.begin(), arguments.end());
			if (isConfigured)
			{
				command.emplace_back(isOwned ? "--wipe" : "--reconfigure");
			}
			std::error_code error;
			fs::remove(stampFile, error);
			const auto start = Clock::now();
			ANPCX_TRY(code, Run({ .arguments = command, .isStdoutToStderr = options.isLoggingToStderr }));
			if (code != 0)
			{
				return Fail("meson setup failed", ErrorKind::Failed);
			}
			report.configureSeconds = SecondsSince(start);
			report.isConfigured = true;
			return isOwned ? WriteFile(stampFile, stamp) : Result<>{};
		}
	}

	Result<Report> BuildWithMeson(const Project& project, const BuildOptions& options)
	{
		if (!options.preset.empty() || (!options.generator.empty() && (options.generator != "Ninja")))
		{
			return Fail("Meson builds take no --preset and only the Ninja generator", ErrorKind::Usage);
		}
		ANPCX_TRY(isVcpkg, IsVcpkgProject(project, options));
		if (isVcpkg && !options.provider.empty())
		{
			return Fail("vcpkg works with CMake only; use --provider conan with Meson", ErrorKind::NotImplemented);
		}
		const auto meson = Which("meson");
		const auto ninja = Which("ninja");
		if (!meson || !ninja)
		{
			return Fail("a Meson project needs meson and ninja on PATH");
		}
		const auto config = ConfigName(project, options);
		Report report{ .buildDirectory = options.buildDirectory.empty() ?
			               project.state / "build" / ("meson-" + (config.empty() ? std::string{ "default" } : config)) :
			               fs::absolute(options.buildDirectory) };
		report.isNinja = true;

		fs::path native;
		ANPCX_TRY(request, CreateDependencyRequest(project, options));
		if (!request.conanfile.empty())
		{
			const auto start = Clock::now();
			ANPCX_TRY(dependencies, InstallDependencies(request));
			report.dependencySeconds = SecondsSince(start);
			report.hasInstalledDependencies = dependencies.isFreshInstall;
			native = dependencies.toolchain;
		}
		ANPCX_CHECK(Setup(project, options, *meson, native, report));

		std::vector<std::string> command{ ninja->string(), "-C", report.buildDirectory.string() };
		if (options.jobs != 0)
		{
			command.insert(command.end(), { "-j", std::to_string(options.jobs) });
		}
		if (!options.target.empty())
		{
			command.push_back(options.target);
		}
		// Meson picks up ccache by itself.
		Environment environment;
		if (!options.isCacheAllowed)
		{
			environment["CCACHE_DISABLE"] = "1";
		}
		const auto ninjaLog = report.buildDirectory / ".ninja_log";
		const auto before = ReadFile(ninjaLog).value_or("");
		const auto start = Clock::now();
		ANPCX_TRY(code, Run({ .arguments = command, .environment = environment, .isStdoutToStderr = options.isLoggingToStderr }));
		report.buildSeconds = SecondsSince(start);
		if (code != 0)
		{
			return Fail("build failed", ErrorKind::Failed);
		}
		report.steps = NewNinjaSteps(before, ReadFile(ninjaLog).value_or(""));
		return report;
	}
}
