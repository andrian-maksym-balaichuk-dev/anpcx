#pragma once

#include <cstdint>

namespace anpcx
{
	/**
	 * @brief The formats a provider can produce and a build system can consume.
	 */
	enum class IntegrationKind : std::uint8_t
	{
		Toolchain,     /**< ToolchainFile */
		MachineFile,   /**< MachineFile */
		CompilerFlags, /**< CompilerFlags */
		None           /**< the build takes nothing from a provider */
	};
}
