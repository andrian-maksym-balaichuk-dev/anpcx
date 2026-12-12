#pragma once

#include "Options.h"

namespace anpcx
{
	/**
	 * @brief Runs one parsed command line.
	 *
	 * @param options The command line.
	 * @return The process exit code.
	 * @throws std::filesystem::filesystem_error If the working directory cannot be read.
	 */
	[[nodiscard]] Result<int> RunCommand(Options options);
}
