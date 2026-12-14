#include <cli/Tree.h>

#include <cli/Report.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <set>

namespace anpcx
{
	namespace
	{
		struct Drawing
		{
			const DependencyGraph& graph; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): lives for one call
			const TreeView& view;         // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members): the same
			std::vector<std::vector<std::size_t>> edges; // what is listed below a node
			std::set<std::size_t> shown;
			std::string text;

			[[nodiscard]] std::string Label(const std::size_t index) const
			{
				const auto& node = graph.nodes[index];
				auto label = node.version.empty() ? node.name : node.name + " " + node.version;
				std::string features;
				for (const auto& feature : node.features) { features += (features.empty() ? " (" : ", ") + feature; }
				label += features.empty() ? features : features + ")";
				return node.isBuildTool ? label + " [build]" : label;
			}

			// `indent` is what stands before the lines of this node's children.
			void Children(const std::size_t index, const std::string& indent, const std::size_t level)
			{
				if (view.depth && (level >= *view.depth))
				{
					return;
				}
				const auto& children = edges[index];
				for (std::size_t i = 0; i < children.size(); ++i)
				{
					const auto child = children[i];
					const auto isLast = i + 1 == children.size();
					const auto isRepeated = !edges[child].empty() && shown.contains(child);
					text += indent + (isLast ? "`-- " : "|-- ") + Label(child) + (isRepeated ? " (*)\n" : "\n");
					if (!isRepeated)
					{
						// A node cut off by the depth is not listed yet.
						if (!view.depth || (level + 1 < *view.depth))
						{
							shown.insert(child);
						}
						Children(child, indent + (isLast ? "    " : "|   "), level + 1);
					}
				}
			}

			void Root(const std::size_t index)
			{
				text += Label(index) + "\n";
				shown.insert(index);
				Children(index, "", 0);
			}
		};
	}

	Result<std::string> RenderTree(const DependencyGraph& graph, const TreeView& view)
	{
		Drawing drawing{ .graph = graph, .view = view, .edges = std::vector<std::vector<std::size_t>>(graph.nodes.size()) };
		for (std::size_t i = 0; i < graph.nodes.size(); ++i)
		{
			for (const auto dependency : graph.nodes[i].dependencies)
			{
				drawing.edges[view.isInverted ? dependency : i].push_back(view.isInverted ? i : dependency);
			}
		}
		if (!view.package.empty())
		{
			// Several versions, or a build tool and a library of one name, are all shown.
			auto isFound = false;
			for (std::size_t i = 1; i < graph.nodes.size(); ++i)
			{
				if (graph.nodes[i].name == view.package)
				{
					isFound = true;
					drawing.Root(i);
				}
			}
			if (!isFound)
			{
				return Fail(view.package + " is not in the dependency graph", ErrorKind::Failed);
			}
		}
		else if (view.isInverted)
		{
			// Everything that requires nothing, with its dependants below.
			for (std::size_t i = 1; i < graph.nodes.size(); ++i)
			{
				if (graph.nodes[i].dependencies.empty())
				{
					drawing.Root(i);
				}
			}
		}
		else if (!graph.nodes.empty())
		{
			drawing.Root(0);
		}
		return drawing.text;
	}

	std::string ToJson(const DependencyGraph& graph)
	{
		auto nodes = nlohmann::json::array();
		for (const auto& node : graph.nodes)
		{
			nodes.push_back(
			    { { "name", node.name },
			      { "version", node.version },
			      { "buildTool", node.isBuildTool },
			      { "dependencies", node.dependencies },
			      { "features", node.features },
			      { "source", node.source } });
		}
		return Document({ { "nodes", nodes } });
	}
}
