#pragma once

#include <platform/Environment.h>
#include <platform/Host.h>

#include <filesystem>
#include <optional>

namespace anpcx
{
	/**
	 * @brief What a Visual Studio developer prompt would set, read from the files on disk.
	 *
	 * @param installation Directory of Visual Studio or its Build Tools.
	 * @param kits Directory of the Windows 10 or 11 SDK.
	 * @param architecture What to compile for, with tools that run on it.
	 * @return INCLUDE, LIB and what to put before PATH; empty when the compiler or the SDK is incomplete.
	 */
	[[nodiscard]] std::optional<Environment>
	VisualStudioEnvironment(const std::filesystem::path& installation, const std::filesystem::path& kits, Architecture architecture);
}
