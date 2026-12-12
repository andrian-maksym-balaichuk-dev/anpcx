#pragma once

#include <filesystem>
#include <string>

namespace anpcx
{
	/**
	 * @brief Identifies the toolchain behind a compiler: the file, what it forwards to, and the SDK.
	 *
	 * @param compiler The compiler.
	 * @return The stamp.
	 */
	[[nodiscard]] std::string CompilerStamp(const std::filesystem::path& compiler);

	/**
	 * @brief What the host adds to a compiler's identity. One source per host, chosen by CMake.
	 *
	 * @return The addition; may be empty.
	 */
	[[nodiscard]] std::string HostToolchainStamp();
}
