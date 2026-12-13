#pragma once

#include <model/Configuration.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief What one configure preset and the presets it inherits from set.
	 */
	struct ResolvedPreset
	{
		std::optional<std::string> toolchain; /**< the file it names */
		BuildType buildType{ BuildType::Default };
		std::string customBuildType;              /**< a CMAKE_BUILD_TYPE that no BuildType names */
		std::vector<std::filesystem::path> files; /**< every file read for it */
		bool isComplete{ true }; /**< false when an included file could not be read, so `files` does not cover it */
	};

	/**
	 * @brief Reads a CMAKE_BUILD_TYPE as CMake does, whatever its case.
	 *
	 * @param text The value.
	 * @return The build type; `Default` for one only the project knows.
	 */
	[[nodiscard]] BuildType ParseBuildType(std::string_view text);

	/**
	 * @brief Reads a configure preset and its inheritance from CMakePresets.json, CMakeUserPresets.json and their includes.
	 *
	 * @param root Project directory.
	 * @param name Preset name.
	 * @return The preset; empty when it or a parent is not found, or it inherits from itself.
	 *         Source, preset name and environment macros are expanded.
	 */
	[[nodiscard]] std::optional<ResolvedPreset> ResolvePreset(const std::filesystem::path& root, const std::string& name);
}
