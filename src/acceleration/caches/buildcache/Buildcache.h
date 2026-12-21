#pragma once

#include <acceleration/CompilerCache.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief BuildCache, used as a compiler launcher that keeps object files.
	 */
	struct Buildcache
	{
		/**
		 * @copydoc CacheEntry::descriptor
		 */
		[[nodiscard]] static consteval CacheEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "buildcache" };
			CacheEntry entry;
			entry.descriptor.id = { "buildcache" };
			entry.descriptor.name = "Buildcache";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
