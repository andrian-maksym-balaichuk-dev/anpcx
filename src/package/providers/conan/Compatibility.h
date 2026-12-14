#pragma once

#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief How a compiler differs from the one a Conan profile names.
	 */
	struct CompilerComparison
	{
		std::string mismatch; /**< another family, so another ABI; empty when the two go together */
		std::string note;     /**< another major version, which these compilers keep compatible; may be empty */
	};

	/**
	 * @brief Compares what a compiler predefines with a profile's `compiler` and `compiler.version`.
	 *
	 * @param macros The compiler's `#define` lines.
	 * @param compiler The profile's compiler; empty compares nothing.
	 * @param version The profile's version.
	 * @param arch Target architecture.
	 * @param library C++ standard library and ABI.
	 * @param os Target operating system.
	 * @return The difference.
	 */
	[[nodiscard]] CompilerComparison CompilerDifference(
	    std::string_view macros,
	    std::string_view compiler,
	    std::string_view version,
	    std::string_view arch = {},
	    std::string_view library = {},
	    std::string_view os = {});
}
