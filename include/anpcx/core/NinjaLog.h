#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace Anpcx
{
	struct Step
	{
		std::string output;
		long milliseconds{ 0 };
	};

	// Steps recorded in `after` that are not in `before`; both are .ninja_log contents.
	[[nodiscard]] std::vector<Step> NewNinjaSteps(std::string_view before, std::string_view after);
}
