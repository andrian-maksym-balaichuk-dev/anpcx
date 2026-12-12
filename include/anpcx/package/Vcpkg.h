#pragma once

#include <anpcx/core/Error.h>

#include <filesystem>
#include <optional>

namespace anpcx
{
	// vcpkg's CMake toolchain, from VCPKG_ROOT or the `vcpkg` on PATH. CMake runs vcpkg itself from it.
	[[nodiscard]] std::optional<std::filesystem::path> FindVcpkgToolchain();
}
