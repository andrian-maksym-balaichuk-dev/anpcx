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
