#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief One resolved package.
	 */
	struct DependencyNode
	{
		std::string name;
		std::string version;
		bool isBuildTool{ false };             /**< runs during the build and is not linked */
		std::vector<std::size_t> dependencies; /**< direct ones, as indexes into the graph */
		std::vector<std::string> features;     /**< vcpkg's features; Conan's options that are not the default */
		std::string source;                    /**< where it came from, when the provider says */
	};

	/**
	 * @brief What a provider resolved. The first node is the project.
	 */
	struct DependencyGraph
	{
		std::vector<DependencyNode> nodes;
	};
}
