#pragma once

#include <cstdint>
#include <string_view>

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
	 * @brief The processor anpcx was compiled for.
	 */
	enum class Architecture : std::uint8_t
	{
		Unknown,
		X86,
		X64,
		Arm32,
		Arm64,
		RiscV64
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

	/**
	 * @brief Names the processor this executable was compiled for.
	 *
	 * @return The architecture.
	 */
	[[nodiscard]] constexpr Architecture CurrentArchitecture()
	{
#if defined(__aarch64__) || defined(_M_ARM64)
		return Architecture::Arm64;
#elif defined(__x86_64__) || defined(_M_X64)
		return Architecture::X64;
#elif defined(__arm__) || defined(_M_ARM)
		return Architecture::Arm32;
#elif defined(__i386__) || defined(_M_IX86)
		return Architecture::X86;
#elif defined(__riscv) && (__riscv_xlen == 64)
		return Architecture::RiscV64;
#else
		return Architecture::Unknown;
#endif
	}

	/**
	 * @brief The system and processor, as one word for reports and cache keys.
	 *
	 * @return Such as "macos-arm64".
	 */
	[[nodiscard]] constexpr std::string_view HostName()
	{
		constexpr auto os = CurrentHost();
		constexpr auto architecture = CurrentArchitecture();
		constexpr auto pick = [](const std::string_view linuxName, const std::string_view macName, const std::string_view windowsName) {
			return (os == HostOS::MacOS) ? macName : ((os == HostOS::Windows) ? windowsName : linuxName);
		};
		switch (architecture)
		{
		case Architecture::X86: return pick("linux-x86", "macos-x86", "windows-x86");
		case Architecture::X64: return pick("linux-x64", "macos-x64", "windows-x64");
		case Architecture::Arm32: return pick("linux-arm32", "macos-arm32", "windows-arm32");
		case Architecture::Arm64: return pick("linux-arm64", "macos-arm64", "windows-arm64");
		case Architecture::RiscV64: return pick("linux-riscv64", "macos-riscv64", "windows-riscv64");
		case Architecture::Unknown: return pick("linux", "macos", "windows");
		default: return "";
		}
	}
}
