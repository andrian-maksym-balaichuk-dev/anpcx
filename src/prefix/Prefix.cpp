#include <prefix/Prefix.h>

#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <map>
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

	bool OwnsLock(const std::string_view text, const std::string_view provider)
	{
		const auto lock = nlohmann::json::parse(text, nullptr, false);
		// A damaged file is still ours to report.
		return lock.is_discarded() || (lock.is_object() && (lock.value("provider", std::string{}) == provider));
	}

	Result<std::vector<LockedPackage>> ReadLock(const PrepareRequest& request, const std::string_view provider)
	{
		const auto text = ReadFile(request.lockfile);
		if (!text)
		{
			if (request.lockPolicy == LockPolicy::Locked)
			{
				return Fail("--locked needs " + request.lockfile.string() + "; create it with `anpcx lock`", ErrorKind::Usage);
			}
			return std::vector<LockedPackage>{};
		}
		const auto lock = nlohmann::json::parse(*text, nullptr, false);
		if (!lock.is_object() || (lock.value("provider", std::string{}) != provider))
		{
			return Fail(request.lockfile.string() + " was not written for " + std::string{ provider } + "; `anpcx update` writes a new one");
		}
		std::vector<LockedPackage> pins;
		for (const auto& item : lock.value("packages", nlohmann::json::array()))
		{
			pins.push_back(
			    { .name = item.value("name", std::string{}),
			      .version = item.value("version", std::string{}),
			      .detail = item.value("detail", std::string{}) });
		}
		const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
		if ((request.lockPolicy == LockPolicy::Locked) && (declared != nullptr))
		{
			for (const auto& requirement : declared->packages)
			{
				if (!std::ranges::contains(pins, requirement.name, &LockedPackage::name))
				{
					return Fail(requirement.name + " is not in " + request.lockfile.string() + "; run `anpcx lock`", ErrorKind::Usage);
				}
			}
		}
		return pins;
	}

	Result<> WriteLock(const fs::path& lockfile, const std::string_view provider, const std::span<const LockedPackage> packages)
	{
		auto list = nlohmann::json::array();
		for (const auto& package : packages)
		{
			list.push_back({ { "name", package.name }, { "version", package.version }, { "detail", package.detail } });
		}
		const nlohmann::json lock{ { "provider", provider }, { "packages", list } };
		return WriteFile(lockfile, lock.dump(2) + "\n");
	}

	namespace
	{
		std::vector<nlohmann::json> CondaRecords(const fs::path& prefix)
		{
			std::vector<nlohmann::json> records;
			std::error_code error;
			for (fs::directory_iterator it{ prefix / "conda-meta", error }, end; !error && (it != end); it.increment(error))
			{
				auto record = nlohmann::json::parse(ReadFile(it->path()).value_or(""), nullptr, false);
				if (record.is_object() && record.contains("name"))
				{
					records.push_back(std::move(record));
				}
			}
			std::ranges::sort(records, {}, [](const nlohmann::json& record) {
				return record.at("name").get<std::string>();
			});
			return records;
		}
	}

	std::vector<LockedPackage> CondaPackages(const fs::path& prefix)
	{
		std::vector<LockedPackage> packages;
		for (const auto& record : CondaRecords(prefix))
		{
			packages.push_back(
			    { .name = record.at("name").get<std::string>(),
			      .version = record.value("version", std::string{}),
			      .detail = record.value("build", std::string{}) });
		}
		return packages;
	}

	DependencyGraph CondaGraph(const fs::path& prefix, const std::span<const std::string> direct)
	{
		DependencyGraph graph{ .nodes = { DependencyNode{} } };
		const auto records = CondaRecords(prefix);
		std::map<std::string, std::size_t> indexes;
		for (const auto& record : records)
		{
			indexes.emplace(record.at("name").get<std::string>(), graph.nodes.size());
			graph.nodes.push_back(
			    { .name = record.at("name").get<std::string>(),
			      .version = record.value("version", std::string{}),
			      .source = record.value("channel", std::string{}) });
		}
		const auto link = [&](DependencyNode& node, const std::string& name) {
			if (const auto found = indexes.find(name); found != indexes.end())
			{
				node.dependencies.push_back(found->second);
			}
		};
		for (const auto& record : records)
		{
			auto& node = graph.nodes[indexes.at(record.at("name").get<std::string>())];
			for (const auto& depends : record.value("depends", std::vector<std::string>{}))
			{
				// "zlib >=1.3,<2.0a0": the name is the first word; "__glibc" is a property of the machine.
				link(node, depends.substr(0, depends.find(' ')));
			}
			std::ranges::sort(node.dependencies);
			node.dependencies.erase(std::ranges::unique(node.dependencies).begin(), node.dependencies.end());
		}
		for (const auto& name : direct) { link(graph.nodes.front(), name); }
		return graph;
	}
}
