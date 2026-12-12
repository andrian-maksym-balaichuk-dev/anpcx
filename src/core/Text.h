#pragma once

#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Removes leading and trailing blanks.
	 *
	 * @param text The text.
	 * @return A view into `text`.
	 */
	[[nodiscard]] std::string_view Trim(std::string_view text);

	/**
	 * @brief Splits text into lines.
	 *
	 * @param text The text.
	 * @return Views into `text`.
	 */
	[[nodiscard]] std::vector<std::string_view> SplitLines(std::string_view text);
}
