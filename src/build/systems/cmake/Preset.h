#pragma once

#include <model/Configuration.h>

#include <filesystem>
#include <optional>
#include <string>

namespace anpcx
{
	/**
	 * @brief What one configure preset and the presets it inherits from set.
	 */
	struct ResolvedPreset
	{
		std::optional<std::string> toolchain; /**< the file it names */
		BuildType buildType{ BuildType::Default };
		std::string customBuildType; /**< a CMAKE_BUILD_TYPE that no BuildType names */
	};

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
