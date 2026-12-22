#pragma once

#include <toolchain/Makefile.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Intel oneAPI DPC++/C++, a Clang under another name.
	 */
	struct Icpx
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define __INTEL_LLVM_COMPILER ");
		}
		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "icpx" };
			static constexpr std::array<std::string_view, 1> CExecutables{ "icx" };
			CompilerEntry entry{
				.cExecutables = CExecutables, .identifies = &Identifies, .compile = &GnuCompile, .link = &GnuLink, .headers = &ParseDependencyFile
			};
			entry.descriptor.id = { "icpx" };
			entry.descriptor.name = "Intel icpx";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
