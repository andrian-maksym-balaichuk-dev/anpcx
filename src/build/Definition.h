#pragma once

#include <build/Request.h>

#include <optional>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief Reads what `-D` gives a variable or option of the build system.
	 *
	 * @param options What the user asked for.
	 * @param name The variable.
	 * @return The value of the last definition, written as NAME=value or NAME:TYPE=value; empty without one.
	 */
	[[nodiscard]] std::optional<std::string> DefinedValue(const BuildOptions& options, std::string_view name);

	/**
	 * @brief Records a build type the user gave as a definition, where it beats a preset, and what is wrong with it.
	 *
	 * @param needs Receives the type.
	 * @param options What the user asked for.
	 * @param definition The definition, for messages.
	 * @param type What it means; `Default` when no build type matches it.
	 */
	void DeclareBuildType(PackageNeeds& needs, const BuildOptions& options, const std::string& definition, BuildType type);
}
