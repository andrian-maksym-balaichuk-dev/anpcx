#include <package/providers/spack/Spack.h>

#include <package/Settings.h>
#include <platform/FileSystem.h>
#include <platform/Process.h>
#include <prefix/Prefix.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <sstream>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::string_view Name{ "spack" };

		Result<fs::path> Program()
		{
			auto found = Which("spack");
			if (!found)
			{
				return Fail({ .message = "spack is not found on PATH", .code = "tool-not-found" });
			}
			return *found;
		}

		std::string Spec(const Requirement& requirement)
		{
			const auto isAny = requirement.version.empty() || (requirement.version == "*");
			return isAny ? requirement.name : requirement.name + "@" + requirement.version;
		}

		// The lockfile's hash names the very build, so it stands in for the version asked for.
		std::string SpecOf(const Requirement& requirement, const std::vector<LockedPackage>& pins)
		{
			const auto pin = std::ranges::find(pins, requirement.name, &LockedPackage::name);
			return ((pin != pins.end()) && !pin->detail.empty()) ? requirement.name + "/" + pin->detail : Spec(requirement);
		}

		// What Spack has installed for a spec; empty when nothing is. `find` exits 1 for none.
		Result<nlohmann::json> Found(const fs::path& program, const std::string& spec)
		{
			std::string output;
			const auto asked = Run({ .arguments = { program.string(), "find", "--json", spec }, .capture = &output });
			auto found = nlohmann::json::parse(asked.value_or(1) == 0 ? output : std::string{}, nullptr, false);
			return (found.is_array() && !found.empty()) ? found.front() : nlohmann::json::object();
		}

		Result<std::vector<std::string>> Install(const PrepareRequest& request, const std::vector<LockedPackage>& pins)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			if (declared == nullptr)
			{
				return Fail("Spack installs what [dependencies] of anpcx.toml lists", ErrorKind::NotImplemented);
			}
			std::vector<std::string> specs;
			for (const auto& requirement : declared->packages)
			{
				ANPCX_TRY(program, Program());
				const auto spec = SpecOf(requirement, pins);
				if (request.network == NetworkPolicy::Offline)
				{
					// Spack would fetch the sources, so it is only asked for what it has.
					ANPCX_TRY(found, Found(program, spec));
					if (found.empty())
					{
						return Fail(spec + " is not installed, and --offline does not install it", ErrorKind::Usage);
					}
				}
				else
				{
					ANPCX_CHECK(RunManager({ program.string(), "install", spec }));
				}
				specs.push_back(spec);
			}
			return specs;
		}

		Result<std::vector<InstalledPrefix>> Prefixes(const PrepareRequest& request)
		{
			ANPCX_TRY(pins, ReadLock(request, Name));
			ANPCX_TRY(specs, Install(request, pins));
			std::vector<InstalledPrefix> installed;
			if (specs.empty())
			{
				return installed;
			}
			ANPCX_TRY(program, Program());
			const auto& packages = std::get<DeclaredRequirements>(request.source).packages;
			for (std::size_t at{ 0 }; at < specs.size(); ++at)
			{
				std::string output;
				ANPCX_CHECK(RunManager({ program.string(), "location", "--install-dir", specs[at] }, {}, &output));
				const fs::path prefix{ output.substr(0, output.find_last_not_of("\r\n") + 1) };
				installed.push_back({ .directory = prefix, .modules = PrefixModules(prefix), .package = packages[at].name });
			}
			return installed;
		}

		Result<std::size_t> Install(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			return installed.size();
		}

		bool HasNothingToInstall(const PrepareRequest& request)
		{
			const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
			return (declared != nullptr) && declared->packages.empty();
		}

		// The nodes of one concrete spec, linked by the hashes Spack gives them.
		void AddNodes(const nlohmann::json& tree, DependencyGraph& graph, std::map<std::string, std::size_t>& indexes, const std::size_t parent)
		{
			const auto nodes = tree.contains("spec") ? tree.at("spec").value("nodes", nlohmann::json::array()) :
			                                           nlohmann::json::array();
			for (const auto& node : nodes)
			{
				indexes.try_emplace(node.value("hash", std::string{}), graph.nodes.size());
				graph.nodes.push_back({ .name = node.value("name", std::string{}), .version = node.value("version", std::string{}) });
			}
			const auto first = graph.nodes.size() - nodes.size();
			for (std::size_t at{ 0 }; at < nodes.size(); ++at)
			{
				for (const auto& dependency : nodes[at].value("dependencies", nlohmann::json::array()))
				{
					const auto found = indexes.find(dependency.value("hash", std::string{}));
					if (found != indexes.end())
					{
						graph.nodes[first + at].dependencies.push_back(found->second);
					}
				}
			}
			if (!nodes.empty())
			{
				graph.nodes[parent].dependencies.push_back(first);
			}
		}

		Result<PackageEnvironment> EnvironmentSpack(const PrepareRequest& request)
		{
			ANPCX_TRY(installed, Prefixes(request));
			if (installed.empty())
			{
				return PackageEnvironment{};
			}
			return UsePrefixes(request, installed);
		}
	}

	Result<std::optional<SyncResult>> SpackProvider::Sync(const SyncRequest& request)
	{
		ANPCX_TRY(count, Install(request));
		return SyncResult{ .dependencies = count, .status = EnvironmentStatus::Installed };
	}

	Result<std::optional<LockResult>> SpackProvider::Lock(const LockRequest& request)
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
		ANPCX_TRY(specs, Install(prepare, pins));
		ANPCX_TRY(program, Program());
		std::vector<LockedPackage> locked;
		for (std::size_t at{ 0 }; at < specs.size(); ++at)
		{
			ANPCX_TRY(found, Found(program, specs[at]));
			const auto hash = found.value("hash", std::string{});
			if (hash.empty())
			{
				return Fail("Spack does not say which build " + specs[at] + " is");
			}
			locked.push_back(
			    { .name = std::get<DeclaredRequirements>(prepare.source).packages[at].name,
			      .version = found.value("version", std::string{}),
			      .detail = hash });
		}
		ANPCX_CHECK(WriteLock(prepare.lockfile, Name, locked));
		return std::optional{ LockResult{ .lockfile = prepare.lockfile } };
	}

	Result<std::optional<DependencyGraph>> SpackProvider::Graph(const SyncRequest& request)
	{
		if (HasNothingToInstall(request))
		{
			return std::optional<DependencyGraph>{};
		}
		ANPCX_TRY(pins, ReadLock(request, Name));
		ANPCX_TRY(specs, Install(request, pins));
		ANPCX_TRY(program, Program());
		DependencyGraph graph{ .nodes = { DependencyNode{} } };
		std::map<std::string, std::size_t> indexes;
		for (const auto& spec : specs)
		{
			ANPCX_TRY(found, Found(program, spec));
			std::string output;
			ANPCX_CHECK(RunManager({ program.string(), "spec", "--json", "/" + found.value("hash", std::string{}) }, {}, &output));
			const auto tree = nlohmann::json::parse(output, nullptr, false);
			if (!tree.is_object() || !tree.contains("spec"))
			{
				return Fail("Spack's answer to `spec --json` for " + spec + " is not one anpcx reads");
			}
			AddNodes(tree, graph, indexes, 0);
		}
		return std::optional{ std::move(graph) };
	}

	bool SpackProvider::OwnsLockfile(const std::string_view text)
	{
		return OwnsLock(text, Name);
	}

	Result<PackageEnvironment> SpackProvider::Prepare(const PrepareRequest& request)
	{
		return EnvironmentSpack(request);
	}

	Result<int> SpackProvider::Tool(const ProviderSettings& settings, const std::span<const std::string> arguments)
	{
		ANPCX_TRY(program, Program());
		ANPCX_TRY(environment, SettingEnvironment(settings, Name, {}));
		std::vector<std::string> command{ program.string() };
		command.insert(command.end(), arguments.begin(), arguments.end());
		return Run({ .arguments = command, .environment = { environment.begin(), environment.end() } });
	}

	bool SpackProvider::IsAvailable()
	{
		return Program().has_value();
	}
}
