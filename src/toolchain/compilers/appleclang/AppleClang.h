#pragma once

#include <toolchain/Makefile.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Apple's Clang.
	 */
	struct AppleClang
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define __apple_build_version__ ");
		}

		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 2> Executables{ "c++", "clang++" };
			static constexpr std::array<std::string_view, 1> CExecutables{ "clang" };
			CompilerEntry entry{
				.cExecutables = CExecutables, .identifies = &Identifies, .compile = &GnuCompile, .link = &GnuLink, .headers = &ParseDependencyFile
			};
			entry.descriptor.id = { "appleclang" };
			entry.descriptor.name = "Apple Clang";
			entry.descriptor.support = { .linuxHost = SupportLevel::Unsupported, .macOS = SupportLevel::Full };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
