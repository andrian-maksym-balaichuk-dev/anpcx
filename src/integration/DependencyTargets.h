#pragma once

#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief How a build file finds and links one direct dependency.
	 */
	struct DependencyTarget
	{
		std::string findName;
		std::string target;
		std::vector<std::string> findArguments{ "REQUIRED" }; /**< what follows the name in find_package */
		std::string package{};                                /**< the dependency it belongs to */
		std::string includeVariable{}; /**< of a port without a target: the variable naming its headers, for `target` */
	};
}
