#include <acceleration/caches/ccache/Ccache.h>

#include <core/Text.h>

namespace anpcx
{
	// Reading the log works with every ccache that writes one (`--print-log-stats` needs 4.10) and costs no process.
	CacheStatistics Ccache::Read(const std::string_view log)
	{
		CacheStatistics statistics;
		for (const auto raw : SplitLines(log))
		{
			const auto line = Trim(raw); // CRLF on Windows
			statistics.hits += ((line == "direct_cache_hit") || (line == "preprocessed_cache_hit")) ? 1 : 0;
			statistics.misses += (line == "cache_miss") ? 1 : 0;
		}
		return statistics;
	}
}
