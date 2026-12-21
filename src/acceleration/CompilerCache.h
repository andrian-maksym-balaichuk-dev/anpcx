#pragma once

#include <model/CacheStatistics.h>
#include <registry/Descriptor.h>

#include <concepts>
#include <cstdint>
#include <span>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief One registered compiler cache.
	 */
	struct CacheEntry
	{
		Descriptor<CacheId> descriptor;
		std::string_view statisticsVariable; /**< names a per-build log file; may be empty */
		std::string_view disableVariable;    /**< set to 1 to turn it off; may be empty */
		std::string_view noDirectVariable;   /**< set to 1 to look up by preprocessed source only; may be empty */
		std::string_view refreshVariable;    /**< force compilation even if a daemon would return a cached object */
		std::string_view reportArgument;     /**< prints its totals; may be empty */
		std::span<const std::string_view> jsonArguments;
		std::string_view countersKey; /**< empty when the counters are the JSON document */
		bool isExplicitOnly{ false }; /**< used only when named: it does more than cache */
		bool (*supportsCl)(std::string_view version){ nullptr };
		/**
		 * @brief Reads the per-build log; null without one.
		 *
		 * @param log Contents of the file.
		 * @return The counts.
		 */
		CacheStatistics (*read)(std::string_view log){ nullptr };
	};

	/**
	 * @brief What a type needs to be registered as a compiler cache.
	 */
	template <class T>
	concept CompilerCache = requires {
		{ T::Entry() } -> std::same_as<CacheEntry>;
	};

	/**
	 * @brief Makes the registry entry of a compiler cache.
	 *
	 * @return The entry.
	 */
	template <CompilerCache T> [[nodiscard]] consteval CacheEntry RegisterCache()
	{
		return T::Entry();
	}
}
