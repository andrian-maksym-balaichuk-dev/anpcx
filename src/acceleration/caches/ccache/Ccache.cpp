#include <acceleration/caches/ccache/Ccache.h>

#include <core/Text.h>

#include <charconv>
#include <memory>

namespace anpcx
{
	bool Ccache::SupportsCl(const std::string_view version)
	{
		constexpr std::string_view Prefix{ "ccache version 4." };
		constexpr int MinimumMinor{ 13 };
		if (!version.starts_with(Prefix))
		{
			return false;
		}
		const auto minor = version.substr(Prefix.size());
		int value{};
		// NOLINTNEXTLINE(bugprone-suspicious-stringview-data-usage): the end is given
		const auto result = std::from_chars(minor.data(), std::to_address(minor.end()), value);
		return (result.ec == std::errc{}) && (value >= MinimumMinor);
	}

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
