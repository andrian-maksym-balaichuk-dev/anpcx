#pragma once

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Variable names and the words each one expands to.
	 */
	using MakeVariables = std::map<std::string, std::vector<std::string>>;

	/**
	 * @brief Reads `NAME = words` assignments, expanded as Make would.
	 *
	 * @param text Makefile text.
	 * @param predefined Variables left to the consumer, such as CONAN_LIB_FLAG.
	 * @return The expanded variables.
	 */
	[[nodiscard]] MakeVariables ParseMakeVariables(std::string_view text, const MakeVariables& predefined);

	/**
	 * @brief Lists the prerequisites in a compiler's -MD dependency file.
	 *
	 * @param text File contents.
	 * @return The prerequisite paths.
	 */
	[[nodiscard]] std::vector<std::string> ParseDependencyFile(std::string_view text);
}
