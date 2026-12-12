#pragma once

#include <filesystem>
#include <string>

namespace anpcx
{
	/**
	 * @brief A CMake toolchain file.
	 */
	struct ToolchainFile
	{
		std::filesystem::path path;
		std::string chainloadVariable; /**< set when it must be told about the user's own toolchain */
	};
}
