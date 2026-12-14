#pragma once

#include <core/Result.h>
#include <workspace/Project.h>

#include <filesystem>
#include <string>

namespace anpcx
{
	/**
	 * @brief Writes a meson.build for an anpcx.toml project, below its state directory.
	 *
	 * @param project The project.
	 * @param directory Where, relative to the state directory.
	 * @return The directory Meson takes as its source directory.
	 */
	[[nodiscard]] Result<std::filesystem::path> GenerateMesonBuild(const Project& project, const std::string& directory);
}
