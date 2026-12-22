#pragma once

#include <toolchain/Compiler.h>

namespace anpcx
{
	/**
	 * @brief The compilation GCC, Clang and Apple Clang share.
	 *
	 * @param request What to compile.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> GnuCompile(const CompileRequest& request);

	/**
	 * @brief Their link of one object.
	 *
	 * @param request What to link.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> GnuLink(const CompileRequest& request);

	/**
	 * @brief nvcc's compilation: GNU's options, which it passes to the host compiler.
	 *
	 * @param request What to compile.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> NvccCompile(const CompileRequest& request);

	/**
	 * @brief nvcc's link, which hands linker options over with -Xlinker.
	 *
	 * @param request What to link.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> NvccLink(const CompileRequest& request);
}
