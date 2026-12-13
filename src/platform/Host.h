#pragma once

#include <array>
#include <cstdint>
#include <string_view>
#include <utility>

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

	// The file that is always empty, and what names of programs and objects end with.
#ifdef _WIN32
	inline constexpr std::string_view NullDevice{ "NUL" };
	inline constexpr std::string_view ExecutableSuffix{ ".exe" };
	inline constexpr std::string_view ObjectSuffix{ ".obj" };
#else
	inline constexpr std::string_view NullDevice{ "/dev/null" };
	inline constexpr std::string_view ExecutableSuffix{};
	inline constexpr std::string_view ObjectSuffix{ ".o" };
#endif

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
		// One row for each HostOS, one column for each Architecture, both in declaration order.
		constexpr std::array<std::array<std::string_view, 6>, 3> Names{ {
			{ "linux", "linux-x86", "linux-x64", "linux-arm32", "linux-arm64", "linux-riscv64" },
			{ "macos", "macos-x86", "macos-x64", "macos-arm32", "macos-arm64", "macos-riscv64" },
			{ "windows", "windows-x86", "windows-x64", "windows-arm32", "windows-arm64", "windows-riscv64" },
		} };
		return Names.at(std::to_underlying(CurrentHost())).at(std::to_underlying(CurrentArchitecture()));
	}
}
