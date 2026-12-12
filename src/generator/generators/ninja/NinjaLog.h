#pragma once

#include <model/Step.h>

#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Finds the steps of the last build.
	 *
	 * @param before .ninja_log before it.
	 * @param after .ninja_log after it.
	 * @return Steps recorded only in `after`.
	 */
	[[nodiscard]] std::vector<Step> NewNinjaSteps(std::string_view before, std::string_view after);
}
