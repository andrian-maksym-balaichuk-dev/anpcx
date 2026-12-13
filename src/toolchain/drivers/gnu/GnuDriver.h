#pragma once

#include <toolchain/Compiler.h>

namespace anpcx
{
	/**
	 * @brief The command line GCC, Clang and Apple Clang share.
	 *
	 * @param request What to build.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> GnuCommand(const CompileRequest& request);
}
