#pragma once

#include <filesystem>
#include <string_view>
#include <system_error>

namespace anpcx
{
	/**
	 * @brief This process, for names no other one uses.
	 *
	 * @return Its identifier.
	 */
	[[nodiscard]] int ProcessId();

	/**
	 * @brief Moves a file over another in one step.
	 *
	 * @param from The new file.
	 * @param to What it replaces.
	 * @return Why it could not, if it could not.
	 */
	[[nodiscard]] std::error_code MoveOver(const std::filesystem::path& from, const std::filesystem::path& to);
}
