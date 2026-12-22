#pragma once

#include <toolchain/Makefile.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Emscripten, which compiles to WebAssembly that node runs.
	 */
	struct Emscripten
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define __EMSCRIPTEN__ ");
		}
		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "em++" };
			static constexpr std::array<std::string_view, 1> CExecutables{ "emcc" };
			CompilerEntry entry{
				.cExecutables = CExecutables, .identifies = &Identifies, .compile = &GnuCompile, .link = &GnuLink, .headers = &ParseDependencyFile
			};
			entry.descriptor.id = { "emscripten" };
			entry.descriptor.name = "Emscripten";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
