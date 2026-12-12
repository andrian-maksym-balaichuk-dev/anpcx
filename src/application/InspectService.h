#pragma once

#include <application/Components.h>

#include <string>

namespace anpcx
{
	/**
	 * @brief Describes a directory as JSON without running a tool or any code from the repository.
	 *
	 * @param components The registry.
	 * @param from Directory to describe.
	 * @return The description.
	 * @throws nlohmann::json::exception If a name is not valid UTF-8.
	 */
	[[nodiscard]] std::string InspectJson(const Components& components, const std::filesystem::path& from);
}
