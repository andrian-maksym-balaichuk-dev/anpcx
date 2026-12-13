// NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange): any job count is a value of Jobs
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
	EXPECT_EQ(options->build.configuration.buildType, anpcx::BuildType::Release);
	EXPECT_EQ(options->build.configuration.jobs, anpcx::Jobs{ 4 });
	EXPECT_EQ(options->build.definitions, (std::vector<std::string>{ "A=1" }));
	EXPECT_EQ(options->format, anpcx::OutputFormat::Json);
	EXPECT_EQ(options->build.policies.lock, anpcx::LockPolicy::Locked);
	EXPECT_EQ(options->build.policies.network, anpcx::NetworkPolicy::Offline);
	EXPECT_EQ(options->build.policies.reuse, anpcx::ReusePolicy::Refresh);
	EXPECT_EQ(options->build.policies.compilerCache, anpcx::CachePolicy::Disabled);
}

TEST(Options, GivenAnEnvironmentAndACompilerWhenParsedThenWhyKeepsItsTopic)
{
	// Given
	const std::vector<std::string> arguments{ "why", "--compiler", "--env", "gcc" };

	// When
	const auto why = Parse(arguments);
	const auto build = Parse({ "build", "--compiler", "clang@21" });

	// Then
	ASSERT_TRUE(why.has_value() && build.has_value());
	EXPECT_EQ(why->topic, "compiler");
	EXPECT_EQ(why->build.environmentName, "gcc");
	EXPECT_EQ(build->build.compiler, "clang@21");
}

TEST(Options, GivenShortFormsWhenParsedThenTheyBecomeCommands)
{
	// Given
	const std::vector<std::string> arguments{ "--debug", "--locked", "--offline", "--help" };

	// When
	const auto options = Parse(arguments);

	// Then
	EXPECT_EQ(options->words.front(), "help");
	EXPECT_EQ(options->build.configuration.buildType, anpcx::BuildType::Debug);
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
        std::vector<std::string>{ "-j", "4abc" },
        std::vector<std::string>{ "-D" }));

TEST(Options, GivenOnlyFrozenWhenParsedThenIsLockedAndOffline)
{
	// Given
	const std::vector<std::string> arguments{ "--frozen", "build" };

	// When
	const auto options = Parse(arguments);

	// Then
	EXPECT_EQ(options->build.policies.lock, anpcx::LockPolicy::Locked);
	EXPECT_EQ(options->build.policies.network, anpcx::NetworkPolicy::Offline);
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
	EXPECT_EQ(options->build.components.provider, "vcpkg");
	EXPECT_EQ(options->build.components.system, "cmake");
	EXPECT_EQ(options->build.components.generator, "Ninja");
}
// NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
