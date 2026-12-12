#pragma once

#include <application/Components.h>

namespace anpcx
{
	/**
	 * @brief Every component the executable ships with, generated from the CMake declarations.
	 *
	 * @return The registry.
	 */
	[[nodiscard]] const Components& DefaultComponents();
}
