#pragma once

#include <core/Result.h>

#include <filesystem>
#include <map>
#include <string>

namespace anpcx
{
	/**
	 * @brief Executable targets of a build, by name.
	 */
	using Executables = std::map<std::string, std::filesystem::path>;

	/**
	 * @brief Picks the executable to run.
	 *
	 * @param executables Executable targets by name.
	 * @param target The wanted name, or empty for the only one.
	 * @return Its path; a usage error when empty and there are several.
	 */
	[[nodiscard]] Result<std::filesystem::path> ChooseExecutable(const Executables& executables, const std::string& target);
}
