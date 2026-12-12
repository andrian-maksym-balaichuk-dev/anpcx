#include <application/InspectService.h>

#include <application/Planner.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		Json ExistingFiles(const fs::path& root, const std::span<const std::string_view> names)
		{
			Json found = Json::array();
			for (const auto name : names)
			{
				if (fs::exists(root / name))
				{
					found.push_back(name);
				}
			}
			return found;
		}

		std::string Kind(const Components& components, const Project& project)
		{
			const auto found = std::ranges::find_if(components.systems, [&](const SystemEntry& system) {
				return std::ranges::any_of(system.descriptor.markers, [&](const std::string_view file) {
					return project.Has(file);
				});
			});
			return (found == components.systems.end()) ? "anpcx" : std::string{ found->descriptor.id.value };
		}
	}

	std::string InspectJson(const Components& components, const fs::path& from)
	{
		const auto project = FindProject(components, from);
		const auto root = project ? project->root : from;
		ProjectFacts facts;
		for (const auto& system : components.systems)
		{
			if (system.inspect != nullptr)
			{
				system.inspect(root, facts);
			}
		}
		Json out{ { "directory", from.string() }, { "root", root.string() } };
		if (project)
		{
			out["kind"] = Kind(components, *project);
			out["confidence"] = facts.isDoubtful ? "low" : "high";
		}
		else
		{
			out["kind"] = "unknown";
			out["confidence"] = "none";
			facts.notes.insert(facts.notes.begin(), project.error().message);
		}
		std::vector<std::string_view> manifests;
		for (const auto& entry : components.providers)
		{
			const auto& provider = entry.descriptor;
			manifests.insert(manifests.end(), provider.markers.begin(), provider.markers.end());
			if (!provider.note.empty() && !ExistingFiles(root, provider.markers).empty())
			{
				facts.notes.emplace_back(provider.note);
			}
		}
		constexpr std::array<std::string_view, 5> Unsupported{ "Makefile", "MODULE.bazel", "xmake.lua", "configure.ac", "BUILD.gn" };
		out["packageManifests"] = ExistingFiles(root, manifests);
		out["unsupportedBuildSystems"] = ExistingFiles(root, Unsupported);
		out["presets"] = facts.presets;
		out["buildDirectories"] = facts.buildDirectories;
		out["gitSubmodules"] = fs::exists(root / ".gitmodules");
		out["notes"] = facts.notes;
		return out.dump(2);
	}
}
