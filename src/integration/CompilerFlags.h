#pragma once

#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Arguments for a plain compiler command.
	 */
	struct CompilerFlags
	{
		std::vector<std::string> compile;
		std::vector<std::string> link; /**< must follow the source file */
	};
}
