#pragma once

#include <build/System.h>

namespace anpcx
{
	/**
	 * @brief Writes the CMakeLists.txt of an anpcx.toml project.
	 *
	 * @param project The project.
	 * @param dependencies Targets to find and link.
	 * @param directory Where below the state directory to write.
	 * @return The source directory to give CMake.
	 */
	[[nodiscard]] Result<std::filesystem::path>
	GenerateCMakeLists(const Project& project, const std::vector<DependencyTarget>& dependencies, const std::string& directory = "gen");

	/**
	 * @brief Reads presets, configured build directories and whether CMakeLists.txt looks like a fragment.
	 *
	 * @param root Project directory.
	 * @param facts Receives what was found.
	 * @throws nlohmann::json::exception On a preset of an unexpected type.
	 */
	void InspectCMakeProject(const std::filesystem::path& root, ProjectFacts& facts);
}
