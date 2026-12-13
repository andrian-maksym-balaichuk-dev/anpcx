#pragma once

#include <core/Error.h>

#include <map>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief Variable names and their values.
	 */
	using Environment = std::map<std::string, std::string>;

	/**
	 * @brief Reads an environment variable.
	 *
	 * @param name Variable name.
	 * @return Its value; empty when unset.
	 */
	[[nodiscard]] std::string GetEnvironment(const std::string& name);

	/**
	 * @brief Sets a variable for this process and what it starts.
	 *
	 * @param name Variable name.
	 * @param value Its value.
	 */
	void SetEnvironment(const std::string& name, const std::string& value);

	/**
	 * @brief Collects inherited variables.
	 *
	 * @param prefix Start of the names.
	 * @return The matching variables.
	 */
	[[nodiscard]] Environment EnvironmentWithPrefix(std::string_view prefix);
}
