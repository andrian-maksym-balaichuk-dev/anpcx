#pragma once

#include <toolchain/Makefile.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief LLVM's Clang.
	 */
	struct Clang
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define __clang__ ") && !macros.contains("#define __apple_build_version__ ");
		}

		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 2> Executables{ "clang++", "c++" };
			static constexpr std::array<std::string_view, 1> CExecutables{ "clang" };
			CompilerEntry entry{
				.cExecutables = CExecutables, .identifies = &Identifies, .compile = &GnuCompile, .link = &GnuLink, .headers = &ParseDependencyFile
			};
			entry.descriptor.id = { "clang" };
			entry.descriptor.name = "Clang";
			entry.descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
