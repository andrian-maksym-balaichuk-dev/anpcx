#pragma once

#include <toolchain/Compiler.h>

namespace anpcx
{
	/**
	 * @brief The compilation `cl` and `clang-cl` share, without what names the header list.
	 *
	 * @param request What to compile; its dependencyFile is left to the caller.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> ClCommand(const CompileRequest& request);

	/**
	 * @brief Their link of one object. GNU spellings of libraries, as Conan and LDFLAGS write them, are translated.
	 *
	 * @param request What to link.
	 * @return The argument vector, the compiler first.
	 */
	[[nodiscard]] std::vector<std::string> ClLink(const CompileRequest& request);

	/**
	 * @brief Lists the headers in the JSON `cl -sourceDependencies` writes.
	 *
	 * @param text File contents.
	 * @return The source and what it included; empty when the file cannot be read.
	 */
	[[nodiscard]] std::vector<std::string> ParseSourceDependencies(std::string_view text);

	/**
	 * @brief Lists the headers `clang-cl -showIncludes` prints. `cl` translates the prefix, so this is not for it.
	 *
	 * @param text The compiler's stdout.
	 * @return What the source included, without the source itself.
	 */
	[[nodiscard]] std::vector<std::string> ParseShowIncludes(std::string_view text);
}
