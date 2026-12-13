#pragma once

#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief One declared dependency.
	 */
	struct Requirement
	{
		std::string name;
		std::string version; /**< a version or a range */
	};

	/**
	 * @brief Whether a version leaves the package manager a choice.
	 *
	 * @param version "*", a range or an exact version.
	 * @return False for an exact version.
	 */
	[[nodiscard]] inline bool IsRange(const std::string_view version)
	{
		return version.find_first_of("*<>=~^ ,|") != std::string_view::npos;
	}
}
