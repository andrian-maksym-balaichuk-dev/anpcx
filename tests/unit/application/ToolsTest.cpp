#include <TestSupport.h>

#include <application/BenchmarkService.h>
#include <application/Optimizer.h>
#include <application/ToolchainService.h>
#include <composition/Registry.h>

TEST(Benchmark, GivenSamplesWhenSummarisedThenStatisticsAreExact)
{
	// Given
	const std::vector<double> samples{ 4, 1, 3, 2 };

	// When
	const auto statistics = anpcx::Summarize(samples);

	// Then
	EXPECT_DOUBLE_EQ(statistics.median, 2.5);
	EXPECT_DOUBLE_EQ(statistics.mean, 2.5);
	EXPECT_DOUBLE_EQ(statistics.p95, 4);
	EXPECT_DOUBLE_EQ(statistics.minimum, 1);
	EXPECT_DOUBLE_EQ(anpcx::Summarize({}).median, 0);
}

TEST(Benchmark, GivenWarmupAndFailuresWhenMeasuredThenOnlySuccessfulRunsCount)
{
	// Given
	auto calls = 0;
	const auto prepare = []() -> anpcx::Result<> { return {}; };
	const auto everyOtherFails = [&]() -> anpcx::Result<> {
		return (++calls % 2 == 0) ? anpcx::Result<>{ anpcx::Fail("no") } : anpcx::Result<>{};
	};

	// When
	const auto measured = anpcx::Measure(4, 1, prepare, everyOtherFails);
	const auto failed = anpcx::Measure(1, 0, prepare, []() -> anpcx::Result<> { return anpcx::Fail("never"); });

	// Then
	ASSERT_TRUE(measured.has_value());
	EXPECT_EQ(calls, 5);
	EXPECT_EQ(measured->samples.size(), 2);
	EXPECT_EQ(measured->failures, 2);
	EXPECT_FALSE(failed.has_value());
}

TEST(Optimizer, GivenEvidenceWhenAnalyzedThenEachProblemIsNamed)
{
	// Given
	using std::chrono::seconds;
	const anpcx::Evidence evidence{ .isCMake = true,
		                            .statistics = anpcx::CacheStatistics{ .hits = 1, .misses = 20 },
		                            .steps = std::vector<anpcx::Step>{ { "slow.cpp.o", seconds{ 12 } }, { "app", seconds{ 11 } } } };

	// When
	const auto found = anpcx::Analyze(evidence);

	// Then
	EXPECT_EQ(found.size(), 5); // cache, Ninja, misses, slow file, linker
}

TEST(Optimizer, GivenAHealthyProjectWhenAnalyzedThenNothingIsSaid)
{
	// Given
	const anpcx::Evidence evidence{ .hasCompilerCache = true, .isCMake = true, .isNinjaInstalled = true };

	// When
	const auto found = anpcx::Analyze(evidence);

	// Then
	EXPECT_TRUE(found.empty());
}

TEST(ToolchainSelection, GivenInstalledCompilersWhenSelectedThenTheNewestMatchWins)
{
	// Given
	const std::vector<anpcx::Toolchain> toolchains{ { "clang", "9.0", "/a/clang++" },
		                                            { "clang", "21.1", "/b/clang++" },
		                                            { "gcc", "15.1", "/c/g++" } };

	// When
	const auto newest = anpcx::SelectToolchain(toolchains, "clang");
	const auto pinned = anpcx::SelectToolchain(toolchains, "clang@9");
	const auto byPath = anpcx::SelectToolchain(toolchains, "/c/g++");

	// Then
	EXPECT_EQ(newest.value().version, "21.1");
	EXPECT_EQ(pinned.value().version, "9.0");
	EXPECT_EQ(byPath.value().compiler, "gcc");
	EXPECT_FALSE(anpcx::SelectToolchain(toolchains, "clang@2").has_value());
}

#ifndef _WIN32
class Toolchains : public anpcx::test::SandboxTest
{};

TEST_F(Toolchains, GivenTheSameVersionInTwoDirectoriesWhenDiscoveredThenBothAreListedOnce)
{
	// Given
	const std::string clang{ "echo '#define __clang__ 1'\necho '#define __clang_major__ 99'\necho '#define "
		                     "__clang_minor__ 0'\n" };
	for (const auto* const directory : { "one", "two" })
	{
		anpcx::test::WriteTool(Root() / directory / "clang++", clang);
		std::filesystem::create_symlink("clang++", Root() / directory / "clang++-99");
	}
	SetEnvironment("PATH", (Root() / "one").string() + ":" + (Root() / "two").string() + ":/bin:/usr/bin");

	// When
	const auto found = anpcx::DiscoverToolchains(anpcx::DefaultComponents());

	// Then
	EXPECT_EQ(std::ranges::count(found, "99.0", &anpcx::Toolchain::version), 2);
}
#endif
