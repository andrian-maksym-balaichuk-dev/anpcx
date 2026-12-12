#pragma once

#include "Options.h"

namespace anpcx
{
	// Returns the process exit code.
	[[nodiscard]] Result<int> RunCommand(Options options);
}
