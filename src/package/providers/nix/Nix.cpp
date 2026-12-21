#include <package/providers/nix/Nix.h>

#include <package/Settings.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>
#include <prefix/Prefix.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::string_view Name{ "nix" };

		Result<fs::path> Program()
		{
			auto found = Which("nix");
			if (!found)
			{
				return Fail({ .message = "nix is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		constexpr std::string_view FlakePin{ "(flake)" };

		std::vector<std::string> NixCommand(const fs::path& program, const std::vector<std::string>& words, const PrepareRequest& request)
		{
			std::vector<std::string> command{ program.string(), "--extra-experimental-features", "nix-command flakes" };
			command.insert(command.end(), words.begin(), words.end());
			if (request.network == NetworkPolicy::Offline)
			{
				command.emplace_back("--offline");
			}
			return command;
		}

		bool HasNothingToInstall(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			return (declared != nullptr) && declared->packages.empty();
		}

		// The flake as the lockfile fixed it, else as anpcx.toml names it.
		Result<std::string> FlakeOf(const PrepareRequest& request, const std::vector<LockedPackage>& pins)
		{
			if (const auto pin = std::ranges::find(pins, FlakePin, &LockedPackage::name); pin != pins.end())
			{
				return pin->version;
			}
			ANPCX_TRY(flake, SettingText(request.settings, Name, "flake"));
			return flake.empty() ? std::string{ "nixpkgs" } : flake;
		}

		// The store paths, one line for each output of the package: the headers and the libraries are apart.
		Result<std::vector<InstalledPrefix>> Prefixes(const PrepareRequest& request, const std::string& flake)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("Nix installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			std::vector<InstalledPrefix> installed;
			for (const auto& requirement : declared->packages)
			{
				if (!requirement.version.empty() && (requirement.version != "*"))
				{
					return Fail("a flake has one version of " + requirement.name + "; write \"*\" and pin the flake instead", ErrorKind::Usage);
				}
				ANPCX_TRY(program, Program());
				std::string output;
				ANPCX_CHECK(RunManager(
				    NixCommand(program, { "build", "--no-link", "--print-out-paths", flake + "#" + requirement.name + "^*" }, request),
				    {}, &output));
				std::istringstream lines{ output };
				for (std::string line; std::getline(lines, line);)
				{
					installed.push_back({ .directory = line, .modules = PrefixModules(line), .package = requirement.name });
				}
			}
			return installed;
		}

		Result<std::vector<InstalledPrefix>> Prefixes(const PrepareRequest& request)
		{
			ANPCX_TRY(pins, ReadLock(request, Name));
			ANPCX_TRY(flake, FlakeOf(request, pins));
			return Prefixes(request, flake);
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			return installed.size();
		}

		Result<PackageEnvironment> EnvironmentNix(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			if (installed.empty())
			{
				return PackageEnvironment{};
			}
			return UsePrefixes(request, installed);
		}

		// "<hash>-zlib-1.3.1" and "<hash>-zlib-1.3.1-dev" are named by what follows the hash.
		DependencyNode NodeOf(const std::string& path)
		{
			const auto base = fs::path{ path }.filename().string();
			const auto name = base.substr(std::min(base.find('-') + 1, base.size()));
			for (std::size_t at{ 0 }; at + 1 < name.size(); ++at)
			{
				if ((name[at] == '-') && (std::isdigit(static_cast<unsigned char>(name[at + 1])) != 0))
				{
					return { .name = name.substr(0, at), .version = name.substr(at + 1), .source = path };
				}
			}
			return { .name = name, .source = path };
		}

		// `nix path-info --json` is a list in older Nix and an object keyed by path in newer.
		std::map<std::string, std::vector<std::string>> References(const nlohmann::json& info)
		{
			std::map<std::string, std::vector<std::string>> references;
			const auto add = [&](const std::string& path, const nlohmann::json& entry) {
				if (entry.is_object())
				{
					references[path] = entry.value("references", std::vector<std::string>{});
				}
			};
			if (info.is_array())
			{
				for (const auto& entry : info) { add(entry.value("path", std::string{}), entry); }
			}
			else if (info.is_object())
			{
				for (const auto& [path, entry] : info.items()) { add(path, entry); }
			}
			return references;
		}
	}

	Result<std::optional<SyncResult>> NixProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	// The flake is pinned to the revision it is now; its packages then are what the lock names.
	Result<std::optional<LockResult>> NixProvider::Lock(const LockRequest& request)
	{
		const auto& prepare = request.prepare;
		if (HasNothingToInstall(prepare))
		{
			return std::optional<LockResult>{};
		}
		std::vector<LockedPackage> pins;
		if (request.pins == PinPolicy::Keep)
		{
			ANPCX_TRY(kept, ReadLock(prepare, Name));
			pins = std::move(kept);
		}
		ANPCX_TRY(program, Program());
		ANPCX_TRY(named, FlakeOf(prepare, pins));
		std::string metadata;
		auto command = NixCommand(program, { "flake", "metadata", "--json", named }, prepare);
		if (request.pins == PinPolicy::Resolve)
		{
			command.emplace_back("--refresh");
		}
		ANPCX_CHECK(RunManager(command, {}, &metadata));
		const auto flake = nlohmann::json::parse(metadata, nullptr, false).value("url", std::string{});
		if (flake.empty())
		{
			return Fail("Nix does not say which revision of " + named + " that is");
		}
		ANPCX_CHECK(Prefixes(prepare, flake));
		std::vector<LockedPackage> locked{ { .name = std::string{ FlakePin }, .version = flake } };
		for (const auto& requirement : std::get<DeclaredRequirements>(prepare.source).packages)
		{
			// The version is a nicety: a package without one is still locked by the flake.
			std::string version;
			if (!RunManager(NixCommand(program, { "eval", "--raw", flake + "#" + requirement.name + ".version" }, prepare), {}, &version))
			{
				version.clear();
			}
			locked.push_back({ .name = requirement.name, .version = version });
		}
		ANPCX_CHECK(WriteLock(prepare.lockfile, Name, locked));
		return std::optional{ LockResult{ .lockfile = prepare.lockfile } };
	}

	Result<std::optional<DependencyGraph>> NixProvider::Graph(const SyncRequest& request)
	{
		if (HasNothingToInstall(request))
		{
			return std::optional<DependencyGraph>{};
		}
		ANPCX_TRY(installed, Prefixes(request));
		ANPCX_TRY(program, Program());
		auto command = NixCommand(program, { "path-info", "--json", "--recursive" }, request);
		for (const auto& prefix : installed) { command.push_back(prefix.directory.string()); }
		std::string output;
		ANPCX_CHECK(RunManager(command, {}, &output));
		const auto references = References(nlohmann::json::parse(output, nullptr, false));
		DependencyGraph graph{ .nodes = { DependencyNode{} } };
		std::map<std::string, std::size_t> indexes;
		for (const auto& [path, unused] : references)
		{
			indexes.emplace(path, graph.nodes.size());
			graph.nodes.push_back(NodeOf(path));
		}
		for (const auto& [path, targets] : references)
		{
			for (const auto& target : targets)
			{
				if (const auto found = indexes.find(target); (found != indexes.end()) && (target != path))
				{
					graph.nodes[indexes.at(path)].dependencies.push_back(found->second);
				}
			}
		}
		for (const auto& prefix : installed)
		{
			if (const auto found = indexes.find(prefix.directory.string()); found != indexes.end())
			{
				graph.nodes.front().dependencies.push_back(found->second);
			}
		}
		return std::optional{ std::move(graph) };
	}

	bool NixProvider::OwnsLockfile(const std::string_view text)
	{
		return OwnsLock(text, Name);
	}

	Result<PackageEnvironment> NixProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentNix(request);
	}

	Result<int> NixProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool NixProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
