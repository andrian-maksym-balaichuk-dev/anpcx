#pragma once


namespace anpcx
{
	/**
	 * @brief Compiler cache hits and misses of one build.
	 */
	struct CacheStatistics
	{
		long hits{ 0 };
		long misses{ 0 };
	};
}
