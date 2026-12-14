#include <package/providers/conan/Graph.h>

#include <nlohmann/json.hpp>

#include <map>

namespace anpcx
{
	namespace
	{
		// Options that differ from what the recipe would do by itself, as "name=value".
		std::vector<std::string> ChangedOptions(const nlohmann::json& node)
		{
			std::vector<std::string> changed;
			const auto options = node.value("options", nlohmann::json{});
			const auto defaults = node.value("default_options", nlohmann::json{});
			if (!options.is_object() || !defaults.is_object())
			{
				return changed;
			}
			// Conan prints the value as text and the default as the recipe wrote it.
			const auto text = [](const nlohmann::json& value) {
				if (value.is_boolean())
				{
					return std::string{ value.get<bool>() ? "True" : "False" };
				}
				return value.is_string() ? value.get<std::string>() : value.dump();
			};
			for (const auto& [name, value] : options.items())
			{
				if (defaults.contains(name) && (text(defaults.at(name)) != text(value)))
				{
					changed.push_back(name + "=" + text(value));
				}
			}
			return changed;
		}
	}

	Result<DependencyGraph> ParseConanGraph(const std::string_view json)
	try
	{
		const auto document = nlohmann::json::parse(json);
		const auto& nodes = document.at("graph").at("nodes");
		// Conan numbers them with strings, "0" the consumer; the object is sorted as text.
		std::map<int, const nlohmann::json*> ordered;
		for (const auto& [id, node] : nodes.items()) { ordered.emplace(std::stoi(id), &node); }
		std::map<std::string, std::size_t> indexes;
		for (const auto& [id, node] : ordered) { indexes.emplace(std::to_string(id), indexes.size()); }
		const auto text = [](const nlohmann::json& node, const char* const key) {
			const auto found = node.find(key);
			return ((found != node.end()) && found->is_string()) ? found->get<std::string>() : std::string{};
		};
		DependencyGraph graph;
		for (const auto& [id, node] : ordered)
		{
			const auto reference = text(*node, "ref");
			const auto slash = reference.find('/');
			DependencyNode entry{ .name = text(*node, "name"), .version = text(*node, "version") };
			// Older Conan releases give only the reference.
			if (entry.name.empty() && (slash != std::string::npos))
			{
				entry.name = reference.substr(0, slash);
				entry.version = reference.substr(slash + 1, reference.find_first_of("@#", slash) - slash - 1);
			}
			entry.isBuildTool = text(*node, "context") == "build";
			entry.features = ChangedOptions(*node);
			entry.source = text(*node, "remote");
			const auto dependencies = node->value("dependencies", nlohmann::json::object());
			for (const auto& [dependency, edge] : dependencies.items())
			{
				if (edge.value("direct", false))
				{
					entry.dependencies.push_back(indexes.at(dependency));
				}
			}
			graph.nodes.push_back(std::move(entry));
		}
		if (graph.nodes.empty())
		{
			return Fail("Conan reported an empty dependency graph");
		}
		return graph;
	}
	catch (const std::exception&) // not JSON, not the shape above, or an identifier that is no number
	{
		return Fail("unexpected dependency graph from Conan");
	}
}
