#pragma once

#include "Options.h"

namespace Anpcx
{
	// Returns the process exit code.
	[[nodiscard]] Result<int> RunCommand(Options options);
}
