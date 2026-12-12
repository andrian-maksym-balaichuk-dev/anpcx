#pragma once

#include <string>

namespace anpcx
{
	/**
	 * @brief How a build file finds and links one direct dependency.
	 */
	struct DependencyTarget
	{
		std::string findName;
		std::string target;
	};
}
