#include <package/providers/xrepo/Xrepo.h>

#include <package/Settings.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>
#include <prefix/Prefix.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::string_view Name{ "xrepo" };

		Result<fs::path> Program()
		{
			auto found = Which("xrepo");
			if (!found)
			{
				return Fail({ .message = "xrepo is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		std::vector<std::string> Command(const fs::path& program, const std::vector<std::string>& verb, const Requirement& requirement)
		{
			std::vector<std::string> command{ program.string() };
			command.insert(command.end(), verb.begin(), verb.end());
			// "name version" is one argument of xrepo's.
			const auto isAny = requirement.version.empty() || (requirement.version == "*");
			command.push_back(isAny ? requirement.name : requirement.name + " " + requirement.version);
			return command;
		}

		// A lockfile's version stands in for the one asked for.
		Requirement Pinned(Requirement requirement, const std::vector<LockedPackage>& pins)
		{
			if (const auto pin = std::ranges::find(pins, requirement.name, &LockedPackage::name); pin != pins.end())
			{
				requirement.version = pin->version;
			}
			return requirement;
		}

		// Empty when xrepo has no such package installed; it exits 0 either way.
		Result<nlohmann::json> Fetch(const fs::path& program, const Requirement& requirement)
		{
			std::string output;
			ANPCX_CHECK(RunManager(Command(program, { "fetch", "--json" }, requirement), {}, &output));
			auto found = nlohmann::json::parse(output, nullptr, false);
			return (found.is_array() && !found.empty()) ? found.front() : nlohmann::json::object();
		}

		Result<std::size_t> Install(const PrepareRequest& request, const std::vector<LockedPackage>& pins)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("xrepo installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			for (const auto& asked : declared->packages)
			{
				ANPCX_TRY(program, Program());
				const auto requirement = Pinned(asked, pins);
				if (request.network == NetworkPolicy::Offline)
				{
					// xrepo cannot be told to stay off the network, so it is not asked to install.
					ANPCX_TRY(found, Fetch(program, requirement));
					if (found.empty())
					{
						return Fail(requirement.name + " is not installed, and --offline does not install it", ErrorKind::Usage);
					}
					continue;
				}
				ANPCX_CHECK(RunManager(Command(program, { "install", "--yes" }, requirement)));
			}
			return declared->packages.size();
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			ANPCX_TRY(pins, ReadLock(request, Name));
			return Install(request, pins);
		}

		bool HasNothingToInstall(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			return (declared != nullptr) && declared->packages.empty();
		}

		Result<PackageEnvironment> EnvironmentXrepo(const PrepareRequest& request)
		{
			ANPCX_TRY(count, Install(request));
			if (count == 0)
			{
				return PackageEnvironment{};
			}
			if (KindOf(request.integration) != IntegrationKind::CompilerFlags)
			{
				return Fail("xrepo gives compiler flags only", ErrorKind::NotImplemented);
			}
			ANPCX_TRY(program, Program());
			ANPCX_TRY(pins, ReadLock(request, Name));
			CompilerFlags flags;
			for (const auto& asked : std::get<DeclaredRequirements>(request.source).packages)
			{
				const auto requirement = Pinned(asked, pins);
				std::string output;
				ANPCX_CHECK(RunManager(Command(program, { "fetch", "--cflags", "--ldflags" }, requirement), {}, &output));
				// Colour codes would become arguments.
				for (std::size_t at{ 0 }; (at = output.find('\x1b')) != std::string::npos;)
				{
					output.erase(at, output.find('m', at) - at + 1);
				}
				for (std::size_t start{ 0 }; (start = output.find_first_not_of(" \r\n\t", start)) != std::string::npos;)
				{
					const auto end = std::min(output.find_first_of(" \r\n\t", start), output.size());
					const auto word = output.substr(start, end - start);
					const auto isLink = word.starts_with("-l") || word.starts_with("-L") || word.starts_with("-Wl,") ||
					    (word == "-framework");
					(isLink ? flags.link : flags.compile).push_back(word);
					start = end;
				}
			}
			return PackageEnvironment{ .integration = std::move(flags) };
		}
	}

	Result<std::optional<SyncResult>> XrepoProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	// xrepo shows only the packages asked for, not what they need, so the lock and the tree stop there.
	Result<std::optional<LockResult>> XrepoProvider::Lock(const LockRequest& request)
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
		ANPCX_CHECK(Install(prepare, pins));
		ANPCX_TRY(program, Program());
		std::vector<LockedPackage> locked;
		for (const auto& asked : std::get<DeclaredRequirements>(prepare.source).packages)
		{
			ANPCX_TRY(found, Fetch(program, Pinned(asked, pins)));
			locked.push_back({ .name = asked.name, .version = found.value("version", std::string{}) });
		}
		ANPCX_CHECK(WriteLock(prepare.lockfile, Name, locked));
		return std::optional{ LockResult{ .lockfile = prepare.lockfile } };
	}

	Result<std::optional<DependencyGraph>> XrepoProvider::Graph(const SyncRequest& request)
	{
		if (HasNothingToInstall(request))
		{
			return std::optional<DependencyGraph>{};
		}
		ANPCX_TRY(pins, ReadLock(request, Name));
		ANPCX_CHECK(Install(request, pins));
		ANPCX_TRY(program, Program());
		DependencyGraph graph{ .nodes = { DependencyNode{} } };
		for (const auto& asked : std::get<DeclaredRequirements>(request.source).packages)
		{
			ANPCX_TRY(found, Fetch(program, Pinned(asked, pins)));
			graph.nodes.front().dependencies.push_back(graph.nodes.size());
			graph.nodes.push_back({ .name = asked.name, .version = found.value("version", std::string{}) });
		}
		return std::optional{ std::move(graph) };
	}

	bool XrepoProvider::OwnsLockfile(const std::string_view text)
	{
		return OwnsLock(text, Name);
	}

	Result<PackageEnvironment> XrepoProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentXrepo(request);
	}

	Result<int> XrepoProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool XrepoProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
