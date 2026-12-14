#include <acceleration/caches/ccache/Ccache.h>

#include <gtest/gtest.h>

TEST(Ccache, GivenAStatsLogWhenReadThenCountsHitsAndMisses)
{
	// Given
	const auto* const log = "# source.cpp\ndirect_cache_hit\npreprocessed_cache_hit\ncache_miss\nlocal_storage_miss\n";

	// When
	const auto statistics = anpcx::Ccache::Read(log);

	// Then
	EXPECT_EQ(statistics.hits, 2);
	EXPECT_EQ(statistics.misses, 1);
}

TEST(Ccache, GivenAStatsLogWithWindowsLineEndsWhenReadThenCountsTheSame)
{
	// Given
	const auto* const log = "# source.cpp\r\ndirect_cache_hit\r\ncache_miss\r\n";

	// When
	const auto statistics = anpcx::Ccache::Read(log);

	// Then
	EXPECT_EQ(statistics.hits, 1);
	EXPECT_EQ(statistics.misses, 1);
}

TEST(Ccache, GivenClWhenDependencyOutputIsRequiredThenOnlyKnownCompatibleVersionsAreUsed)
{
	EXPECT_FALSE(anpcx::Ccache::SupportsCl("ccache version 4.12.1"));
	EXPECT_FALSE(anpcx::Ccache::SupportsCl("unknown"));
	EXPECT_TRUE(anpcx::Ccache::SupportsCl("ccache version 4.13\n"));
	EXPECT_TRUE(anpcx::Ccache::SupportsCl("ccache version 4.14.4"));
}
