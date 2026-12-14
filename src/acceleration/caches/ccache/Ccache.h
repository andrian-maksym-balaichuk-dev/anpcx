#pragma once

#include <acceleration/CompilerCache.h>
#include <model/CacheStatistics.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief ccache, with per-build statistics read from its stats log.
	 */
	struct Ccache
	{
		/** @brief Whether this version preserves cl's dependency output. */
		[[nodiscard]] static bool SupportsCl(std::string_view version);

		/**
		 * @brief Counts the hits and misses of one build.
		 *
		 * @param log The stats log: one counter per line.
		 * @return The counts.
		 */
		[[nodiscard]] static CacheStatistics Read(std::string_view log);

		/**
		 * @copydoc CacheEntry::descriptor
		 */
		[[nodiscard]] static consteval CacheEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "ccache" };
			static constexpr std::array<std::string_view, 2> JsonArguments{ "--print-stats", "--format=json" };
			CacheEntry entry{ .statisticsVariable = "CCACHE_STATSLOG",
				              .disableVariable = "CCACHE_DISABLE",
				              .noDirectVariable = "CCACHE_NODIRECT",
				              .reportArgument = "--show-stats",
				              .jsonArguments = JsonArguments,
				              .supportsCl = &SupportsCl,
				              .read = &Read };
			entry.descriptor.id = { "ccache" };
			entry.descriptor.name = "ccache";
			entry.descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Full, .windows = SupportLevel::Partial };
			entry.descriptor.executables = Executables;
			return entry;
		}
	};
}
