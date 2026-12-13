#pragma once

#include <toolchain/Makefile.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief GCC, MinGW included.
	 */
	struct Gcc
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define __GNUC__ ") && !macros.contains("#define __clang__ ");
		}

		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 2> Executables{ "g++", "c++" };
			static constexpr std::array<std::string_view, 1> CExecutables{ "gcc" };
			CompilerEntry entry{
				.cExecutables = CExecutables, .identifies = &Identifies, .compile = &GnuCompile, .link = &GnuLink, .headers = &ParseDependencyFile
			};
			entry.descriptor.id = { "gcc" };
			entry.descriptor.name = "GCC";
			entry.descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
