#pragma once

#include <acceleration/CompilerCache.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief sccache, used as a compiler launcher.
	 */
	struct Sccache
	{
		/**
		 * @copydoc CacheEntry::descriptor
		 */
		[[nodiscard]] static consteval CacheEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "sccache" };
			static constexpr std::array<std::string_view, 2> JsonArguments{ "--show-stats", "--stats-format=json" };
			CacheEntry entry{ .refreshVariable = "SCCACHE_RECACHE",
				              .reportArgument = "--show-stats",
				              .jsonArguments = JsonArguments,
				              .countersKey = "stats" };
			entry.descriptor.id = { "sccache" };
			entry.descriptor.name = "sccache";
			entry.descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
