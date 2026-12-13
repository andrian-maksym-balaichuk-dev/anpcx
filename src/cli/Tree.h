#pragma once

#include <core/Result.h>
#include <model/DependencyGraph.h>

#include <optional>
#include <string>

namespace anpcx
{
	/**
	 * @brief Which part of a graph `tree` shows.
	 */
	struct TreeView
	{
		std::optional<std::size_t> depth; /**< levels below the first line */
		std::string package;              /**< start here instead of the project */
		bool isInverted{ false };         /**< show who requires a package, not what it requires */
	};

	/**
	 * @brief Draws a graph. A package's dependencies are listed once; (*) marks a repetition.
	 *
	 * @param graph The graph.
	 * @param view What to show.
	 * @return The lines; an error for a package that is not in the graph.
	 */
	[[nodiscard]] Result<std::string> RenderTree(const DependencyGraph& graph, const TreeView& view);

	/**
	 * @brief The graph as `--json` prints it.
	 *
	 * @param graph The graph.
	 * @return JSON text.
	 */
	[[nodiscard]] std::string ToJson(const DependencyGraph& graph);
}
