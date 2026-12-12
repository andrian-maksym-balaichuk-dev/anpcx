#pragma once

#include <cstdint>

namespace anpcx
{
	/**
	 * @brief The operating system anpcx runs on. Compilation targets are a separate matter.
	 */
	enum class HostOS : std::uint8_t
	{
		Linux,
		MacOS,
		Windows
	};

	/**
	 * @brief Names the system this executable was compiled for.
	 *
	 * @return The host.
	 */
	[[nodiscard]] constexpr HostOS CurrentHost()
	{
#ifdef __APPLE__
		return HostOS::MacOS;
#elifdef _WIN32
		return HostOS::Windows;
#else
		return HostOS::Linux;
#endif
	}
}
