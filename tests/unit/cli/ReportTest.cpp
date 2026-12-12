#include <cli/Report.h>

#include <TestSupport.h>

#include <nlohmann/json.hpp>

namespace
{
	anpcx::BuildResult Full()
	{
		return { .configure = anpcx::ConfigureStatus::Performed,
			     .dependencies = anpcx::EnvironmentStatus::Installed,
			     .configureTime = anpcx::Seconds{ 1 },
			     .compilerCache = "ccache",
			     .statistics = anpcx::CacheStatistics{ .hits = 2, .misses = 3 },
			     .steps = std::vector<anpcx::Step>{ { .output = "slow.o", .duration = std::chrono::milliseconds{ 900 } },
			                                        { .output = "a.o", .duration = std::chrono::milliseconds{ 10 } },
			                                        { .output = "b.obj", .duration = std::chrono::milliseconds{ 10 } },
			                                        { .output = "c.pcm", .duration = std::chrono::milliseconds{ 10 } },
			                                        { .output = "app", .duration = std::chrono::milliseconds{ 50 } } } };
	}

	std::string Profile(const anpcx::BuildResult& report)
	{
		testing::internal::CaptureStdout();
		anpcx::PrintProfile(report);
		return testing::internal::GetCapturedStdout();
	}

	class Report : public anpcx::test::SandboxTest
	{};
}

TEST_F(Report, GivenAFullReportWhenSummarizedThenNamesEveryPart)
{
	// Given
	const auto report = Full();

	// When
	const auto text = anpcx::Summary(report);
	const auto json = nlohmann::json::parse(anpcx::ToJson(report));

	// Then
	EXPECT_EQ(text, "anpcx: built in 1.00s (configure 1.00s, dependencies 0.00s, 5 steps, ccache 2 hit / 3 miss)");
	EXPECT_EQ(json["cacheHits"], 2);
	EXPECT_EQ(json["steps"].size(), 5U);
}

TEST_F(Report, GivenAnEmptyReportWhenSummarizedThenSaysWhatIsUnknown)
{
	// Given
	const anpcx::BuildResult report{};

	// When
	const auto text = anpcx::Summary(report);
	const auto json = nlohmann::json::parse(anpcx::ToJson(report));

	// Then
	EXPECT_EQ(text, "anpcx: built in 0.00s (configure skipped)");
	EXPECT_TRUE(json["compilerCache"].is_null());
	EXPECT_TRUE(json["steps"].is_null());
}

TEST_F(Report, GivenASlowUnitWhenProfiledThenPointsItOut)
{
	// Given
	const auto report = Full();

	// When
	const auto text = Profile(report);

	// Then
	EXPECT_TRUE(text.contains("compiled 4 units"));
	EXPECT_TRUE(text.contains("hint: slow.o"));
	EXPECT_TRUE(text.contains("ccache, 2 hit / 3 miss"));
}

TEST_F(Report, GivenMissingDataWhenProfiledThenSaysSoAndSuggestsTools)
{
	// Given
	SetEnvironment("PATH", Root().string());
	anpcx::BuildResult nothingRebuilt{ .compilerCache = "sccache", .steps = std::vector<anpcx::Step>{} };

	// When
	const auto bare = Profile({});
	const auto rebuilt = Profile(nothingRebuilt);

	// Then
	EXPECT_TRUE(bare.contains("compiler cache: none"));
	EXPECT_TRUE(bare.contains("unavailable"));
	EXPECT_TRUE(bare.contains("install Ninja"));
	EXPECT_TRUE(bare.contains("no compiler cache installed"));
	EXPECT_TRUE(rebuilt.contains("nothing was rebuilt"));
	EXPECT_TRUE(rebuilt.contains("no statistics"));
}
