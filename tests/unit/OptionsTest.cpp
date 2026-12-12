#include <cli/Options.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace
{
	anpcx::Result<anpcx::Options> Parse(const std::vector<std::string>& arguments)
	{
		return anpcx::ParseOptions(arguments);
	}

	class BadArguments : public ::testing::TestWithParam<std::vector<std::string>>
	{};
}

TEST(Options, GivenEveryOptionWhenParsedThenFillsTheBuildOptions)
{
	// Given
	const std::vector<std::string> arguments{ "run",         "--release", "--json",   "--frozen", "--refresh",
		                                      "--no-cache",  "--preset",  "p",        "--target", "t",
		                                      "--build-dir", "d",         "--with",   "fmt",      "-j",
		                                      "4",           "-DA=1",     "file.cpp", "--",       "--release" };

	// When
	const auto options = Parse(arguments);

	// Then
	ASSERT_TRUE(options.has_value());
	EXPECT_EQ(options->words, (std::vector<std::string>{ "run", "file.cpp" }));
	EXPECT_EQ(options->passthrough, (std::vector<std::string>{ "--release" }));
	EXPECT_EQ(options->packages, (std::vector<std::string>{ "fmt" }));
	EXPECT_EQ(options->build.config, "Release");
	EXPECT_EQ(options->build.jobs, 4);
	EXPECT_EQ(options->build.definitions, (std::vector<std::string>{ "A=1" }));
	EXPECT_TRUE(options->isJson && options->build.isLocked && options->build.isOffline);
	EXPECT_TRUE(options->build.isRefreshing);
	EXPECT_FALSE(options->build.isCacheAllowed);
}

TEST(Options, GivenShortFormsWhenParsedThenTheyBecomeCommands)
{
	// Given
	const std::vector<std::string> arguments{ "--debug", "--locked", "--offline", "--help" };

	// When
	const auto options = Parse(arguments);

	// Then
	EXPECT_EQ(options->words.front(), "help");
	EXPECT_EQ(options->build.config, "Debug");
	EXPECT_EQ(Parse({ "--version" })->words.front(), "version");
	EXPECT_EQ(Parse({ "-h" })->words.front(), "help");
}

TEST_P(BadArguments, GivenBadArgumentsWhenParsedThenIsAUsageError)
{
	// Given
	const auto& arguments = GetParam();

	// When
	const auto options = Parse(arguments);

	// Then
	ASSERT_FALSE(options.has_value());
	EXPECT_EQ(options.error().kind, anpcx::ErrorKind::Usage);
}

INSTANTIATE_TEST_SUITE_P(
    Options,
    BadArguments,
    ::testing::Values(
        std::vector<std::string>{ "--nope" },
        std::vector<std::string>{ "--preset" },
        std::vector<std::string>{ "-j", "zero" },
        std::vector<std::string>{ "-D" }));

TEST(Options, GivenOnlyFrozenWhenParsedThenIsLockedAndOffline)
{
	// Given
	const std::vector<std::string> arguments{ "--frozen", "build" };

	// When
	const auto options = Parse(arguments);

	// Then
	EXPECT_TRUE(options->build.isLocked);
	EXPECT_TRUE(options->build.isOffline);
}

TEST(Options, GivenToolChoicesWhenParsedThenTheyAreKept)
{
	// Given
	const std::vector<std::string> arguments{ "build", "--provider",  "vcpkg", "--system",
		                                      "cmake", "--generator", "Ninja" };

	// When
	const auto options = Parse(arguments);

	// Then
	ASSERT_TRUE(options.has_value());
	EXPECT_EQ(options->build.provider, "vcpkg");
	EXPECT_EQ(options->build.system, "cmake");
	EXPECT_EQ(options->build.generator, "Ninja");
}
