#pragma once

#include <acceleration/CompilerCache.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief distcc, used as a compiler launcher; its hosts are its own settings, such as DISTCC_HOSTS.
	 */
	struct Distcc
	{
		/**
		 * @copydoc CacheEntry::descriptor
		 */
		[[nodiscard]] static consteval CacheEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "distcc" };
			CacheEntry entry{ .isExplicitOnly = true };
			entry.descriptor.id = { "distcc" };
			entry.descriptor.name = "distcc";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
