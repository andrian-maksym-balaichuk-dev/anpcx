#pragma once

#include <string>

namespace anpcx
{
	/**
	 * @brief One declared dependency.
	 */
	struct Requirement
	{
		std::string name;
		std::string version; /**< a version or a range */
	};
}
