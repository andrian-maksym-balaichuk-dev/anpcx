#pragma once

#include <string_view>
#include <vector>

namespace Anpcx
{
	[[nodiscard]] std::string_view Trim(std::string_view text);

	// The views point into `text`.
	[[nodiscard]] std::vector<std::string_view> SplitLines(std::string_view text);
}
