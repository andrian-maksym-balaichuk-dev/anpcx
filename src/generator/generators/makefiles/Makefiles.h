#pragma once

#include <generator/Generator.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Unix Makefiles, built through the build system.
	 */
	struct MakefilesGenerator
	{
		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "make" };
			GeneratorDescriptor descriptor;
			descriptor.id = { "makefiles" };
			descriptor.name = "Unix Makefiles";
			descriptor.support = { .linuxHost = SupportLevel::Delegated, .macOS = SupportLevel::Delegated, .windows = SupportLevel::Delegated };
			descriptor.executables = Executables;
			return descriptor;
		}
	};
}
