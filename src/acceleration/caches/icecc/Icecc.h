#pragma once

#include <acceleration/CompilerCache.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief icecc (Icecream), used as a compiler launcher; its scheduler is its own setting, such as ICECC_SCHEDULER.
	 */
	struct Icecc
	{
		/**
		 * @copydoc CacheEntry::descriptor
		 */
		[[nodiscard]] static consteval CacheEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "icecc" };
			CacheEntry entry{ .isExplicitOnly = true };
			entry.descriptor.id = { "icecc" };
			entry.descriptor.name = "Icecc";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
