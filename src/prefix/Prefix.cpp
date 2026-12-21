#include <prefix/Prefix.h>

#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <set>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::array<std::string_view, 3> ModuleDirectories{ "lib/pkgconfig", "lib64/pkgconfig", "share/pkgconfig" };

		// CMake reads a backslash in a quoted argument as an escape.
		std::string Quoted(const fs::path& path)
		{
			return "\"" + path.generic_string() + "\"";
		}

		// A CMake file anpcx writes links a target, and pkg-config is what names the libraries.
		Result<DependencyTarget> FindModule(const fs::path& modules, const InstalledPrefix& prefix)
		{
			const auto name = "anpcx-" + prefix.package;
			std::string search;
			for (const auto directory : ModuleDirectories)
			{
				const auto* const separator = (CurrentHost() == HostOS::Windows) ? ";" : ":";
				search += (search.empty() ? "" : separator) + (prefix.directory / directory).generic_string();
			}
			std::string wanted;
			for (const auto& module : prefix.modules) { wanted += " " + module; }
			ANPCX_CHECK(WriteFile(
			    modules / ("Find" + name + ".cmake"),
			    "find_package(PkgConfig REQUIRED)\nset(ENV{PKG_CONFIG_LIBDIR} \"" + search + "\")\nset(ENV{PKG_CONFIG_PATH} \"\")\npkg_check_modules(" +
			        name + " REQUIRED GLOBAL IMPORTED_TARGET" + wanted + ")\nif(NOT TARGET anpcx::" + prefix.package +
			        ")\n  add_library(anpcx::" + prefix.package + " ALIAS PkgConfig::" + name + ")\nendif()\n"));
			return DependencyTarget{ .findName = name, .target = "anpcx::" + prefix.package, .package = prefix.package };
		}

		Result<PackageEnvironment>
		Toolchain(const PrepareRequest& request, const ToolchainRequest& wanted, const std::span<const InstalledPrefix> prefixes)
		{
			ANPCX_CHECK(RejectPresetToolchain(wanted, "anpcx-prefix.cmake", "dependencies need one"));
			std::string text;
			if (const auto included = IncludedToolchain(wanted, "anpcx-prefix.cmake"); !included.empty())
			{
				text = "include(" + Quoted(included) + ")\n";
			}
			const auto directory = request.output.empty() ? request.directory : request.output;
			text += "list(PREPEND CMAKE_MODULE_PATH " + Quoted(directory / "modules") + ")\n";
			PackageEnvironment environment;
			std::set<fs::path> searched;
			for (const auto& prefix : prefixes)
			{
				if (!searched.insert(prefix.directory).second)
				{
					continue;
				}
				text += "list(PREPEND CMAKE_PREFIX_PATH " + Quoted(prefix.directory) + ")\n";
				text += "list(APPEND CMAKE_BUILD_RPATH " + Quoted(prefix.directory / "lib") + ")\n";
			}
			for (const auto& prefix : prefixes)
			{
				if (!prefix.package.empty() && !prefix.modules.empty())
				{
					ANPCX_TRY(target, FindModule(directory / "modules", prefix));
					environment.targets.push_back(std::move(target));
				}
			}
			const auto file = directory / "anpcx-prefix.cmake";
			ANPCX_CHECK(WriteFile(file, text));
			environment.integration = ToolchainFile{ .path = file };
			return environment;
		}

		Result<PackageEnvironment> Flags(const std::span<const InstalledPrefix> prefixes)
		{
			auto program = Which("pkg-config");
			program = program ? program : Which("pkgconf");
			if (!program)
			{
				return Fail({ .message = "linking installed packages without CMake needs pkg-config on PATH", .code = "tool-not-found" });
			}
			const std::string separator{ (CurrentHost() == HostOS::Windows) ? ";" : ":" };
			std::string search;
			std::vector<std::string> modules;
			CompilerFlags flags;
			for (const auto& prefix : prefixes)
			{
				for (const auto directory : ModuleDirectories)
				{
					search += (search.empty() ? "" : separator) + (prefix.directory / directory).string();
				}
				modules.insert(modules.end(), prefix.modules.begin(), prefix.modules.end());
			}
			if (modules.empty())
			{
				return Fail("the installed packages name no pkg-config module, so there are no flags for them; a CMake project can still find them");
			}
			// Only these directories: a module of the system must not stand in for a missing one.
			const Environment environment{ { "PKG_CONFIG_LIBDIR", search }, { "PKG_CONFIG_PATH", "" } };
			for (const auto& [what, into] : { std::pair{ "--cflags", &flags.compile }, std::pair{ "--libs", &flags.link } })
			{
				std::vector<std::string> command{ program->string(), "--print-errors", what };
				command.insert(command.end(), modules.begin(), modules.end());
				std::string output;
				ANPCX_CHECK(RunManager(command, environment, &output));
				for (std::size_t start{ 0 }; (start = output.find_first_not_of(" \r\n\t", start)) != std::string::npos;)
				{
					const auto end = std::min(output.find_first_of(" \r\n\t", start), output.size());
					into->push_back(output.substr(start, end - start));
					start = end;
				}
			}
			if (CurrentHost() != HostOS::Windows)
			{
				for (const auto& prefix : prefixes)
				{
					flags.link.push_back("-Wl,-rpath," + (prefix.directory / "lib").string());
				}
			}
			return PackageEnvironment{ .integration = std::move(flags) };
		}
	}

	Result<PackageEnvironment> UsePrefixes(const PrepareRequest& request, const std::span<const InstalledPrefix> prefixes)
	{
		if (const auto* const wanted = std::get_if<ToolchainRequest>(&request.integration))
		{
			return Toolchain(request, *wanted, prefixes);
		}
		if (KindOf(request.integration) != IntegrationKind::CompilerFlags)
		{
			return Fail("installed packages reach CMake and compiler flags only", ErrorKind::NotImplemented);
		}
		return Flags(prefixes);
	}

	std::vector<std::string> PrefixModules(const fs::path& prefix)
	{
		std::vector<std::string> modules;
		for (const auto directory : ModuleDirectories)
		{
			std::error_code error;
			for (fs::directory_iterator it{ prefix / directory, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().extension() == ".pc")
				{
					modules.push_back(it->path().stem().string());
				}
			}
		}
		std::ranges::sort(modules);
		return modules;
	}

	std::vector<std::string> CondaModules(const fs::path& prefix, const std::span<const std::string> packages)
	{
		std::vector<std::string> modules;
		std::error_code error;
		for (fs::directory_iterator it{ prefix / "conda-meta", error }, end; !error && (it != end); it.increment(error))
		{
			const auto record = nlohmann::json::parse(ReadFile(it->path()).value_or(""), nullptr, false);
			if (!record.is_object() || !std::ranges::contains(packages, record.value("name", std::string{})))
			{
				continue;
			}
			for (const auto& file : record.value("files", std::vector<std::string>{}))
			{
				if (const fs::path path{ file }; path.extension() == ".pc")
				{
					modules.push_back(path.stem().string());
				}
			}
		}
		std::ranges::sort(modules);
		return modules;
	}

	Result<> RunManager(const std::vector<std::string>& command, const Environment& environment, std::string* const capture)
	{
		ANPCX_TRY(code, Run({ .arguments = command, .environment = environment, .capture = capture, .areErrorsCaptured = false, .output = OutputRouting::Stderr }));
		if (code != 0)
		{
			return Fail(fs::path{ command.front() }.filename().string() + " failed (see its output above)", ErrorKind::Failed);
		}
		return {};
	}
}
