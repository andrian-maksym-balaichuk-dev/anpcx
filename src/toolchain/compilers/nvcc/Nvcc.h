#pragma once

#include <toolchain/Makefile.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief NVIDIA's nvcc, which hands what is not CUDA to the host compiler.
	 */
	struct Nvcc
	{
		/**
		 * @copydoc CompilerEntry::identifies
		 */
		[[nodiscard]] static bool Identifies(const std::string_view macros)
		{
			return macros.contains("#define __NVCC__ ");
		}
		/**
		 * @copydoc CompilerEntry::descriptor
		 */
		[[nodiscard]] static consteval CompilerEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "nvcc" };
			static constexpr std::array<std::string_view, 1> CExecutables{ "nvcc" };
			CompilerEntry entry{
				.cExecutables = CExecutables, .identifies = &Identifies, .compile = &NvccCompile, .link = &NvccLink, .headers = &ParseDependencyFile
			};
			entry.descriptor.id = { "nvcc" };
			entry.descriptor.name = "NVCC";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
