#pragma once

#include <build/backends/cmake/Build.h>

namespace anpcx
{
	// Build() for a meson.build project, with the project lock already held.
	[[nodiscard]] Result<Report> BuildWithMeson(const Project& project, const BuildOptions& options);
}
