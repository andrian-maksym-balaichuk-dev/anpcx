#pragma once

#include <core/Result.h>
#include <model/DependencyGraph.h>

#include <string_view>

namespace anpcx
{
	/**
	 * @brief Reads what `conan graph info` and `conan install` print with --format=json.
	 *
	 * @param json The output.
	 * @return The graph, its first node the consumer.
	 */
	[[nodiscard]] Result<DependencyGraph> ParseConanGraph(std::string_view json);
}
