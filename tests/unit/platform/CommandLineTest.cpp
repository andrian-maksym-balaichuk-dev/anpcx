#include <platform/CommandLine.h>

#include <gtest/gtest.h>

namespace
{
	class CommandLine : public ::testing::TestWithParam<std::pair<const char*, const char*>>
	{};
}

TEST_P(CommandLine, GivenAnArgumentWhenJoinedThenTheRuntimeReadsItBack)
{
	// Given
	const auto [argument, expected] = GetParam();

	// When
	const auto line = anpcx::WindowsCommandLine({ "p", argument });

	// Then
	EXPECT_EQ(line, std::string{ "p " } + expected);
}

namespace
{
	class Batch : public ::testing::TestWithParam<std::pair<const char*, const char*>>
	{};

	class Hostile : public ::testing::TestWithParam<const char*>
	{};
}

TEST_P(Batch, GivenAnArgumentWhenWrittenForCmdThenItStaysQuoted)
{
	// Given
	const auto [argument, expected] = GetParam();

	// When
	const auto line = anpcx::BatchCommandLine(R"(C:\a b\cl.cmd)", std::vector<std::string>{ argument });

	// Then
	EXPECT_EQ(line, std::string{ R"(cmd.exe /d /s /v:off /c ""C:\a b\cl.cmd" )" } + expected + '"');
}

INSTANTIATE_TEST_SUITE_P(
    Windows,
    Batch,
    ::testing::Values(
        std::pair{ "plain", R"("plain")" },
        std::pair{ "", R"("")" },
        std::pair{ "two words & calc | more > x ^ !y!", R"("two words & calc | more > x ^ !y!")" },
        std::pair{ R"(C:\my dir\)", R"("C:\my dir\\")" },
        std::pair{ R"(\\)", R"("\\\\")" },
        std::pair{ "ünï", R"("ünï")" }));

TEST_P(Hostile, GivenWhatCmdWouldReadDifferentlyWhenWrittenThenItIsRefused)
{
	// Given
	const auto argument = std::string{ GetParam() };

	// When
	const auto asArgument = anpcx::BatchCommandLine("cl.cmd", std::vector<std::string>{ argument });
	const auto asScript = anpcx::BatchCommandLine(argument + ".cmd", {});

	// Then
	EXPECT_FALSE(asArgument.has_value());
	EXPECT_FALSE(asScript.has_value());
}

INSTANTIATE_TEST_SUITE_P(Windows, Hostile, ::testing::Values("%PATH%", "a\"&calc", "a\nb", "a\rb"));

TEST(BatchLine, GivenMoreThanCmdTakesWhenWrittenThenItIsRefused)
{
	// Given
	const std::vector<std::string> arguments{ std::string(9000, 'a') };

	// When
	const auto line = anpcx::BatchCommandLine("cl.cmd", arguments);

	// Then
	EXPECT_FALSE(line.has_value());
}

INSTANTIATE_TEST_SUITE_P(
    Windows,
    CommandLine,
    ::testing::Values(
        std::pair{ "plain", "plain" },
        std::pair{ "", R"("")" },
        std::pair{ "two words", R"("two words")" },
        std::pair{ R"(C:\dir\)", R"(C:\dir\)" },
        std::pair{ R"(C:\my dir\)", R"("C:\my dir\\")" },
        std::pair{ R"(say "hi")", R"("say \"hi\"")" },
        std::pair{ R"(a\"b)", R"("a\\\"b")" }));
