#include <anpcx/core/Text.h>

#include <gtest/gtest.h>

#include <string_view>
#include <vector>

TEST(Text, GivenPaddedTextWhenTrimmedThenKeepsTheInside)
{
	// Given
	const std::string_view padded{ " \ta b\r " };

	// When
	const auto trimmed = anpcx::Trim(padded);

	// Then
	EXPECT_EQ(trimmed, "a b");
	EXPECT_TRUE(anpcx::Trim(" \t").empty());
}

TEST(Text, GivenLinesWithAndWithoutAFinalNewlineWhenSplitThenReturnsEachLine)
{
	// Given
	const std::vector<std::string_view> expected{ "a", "", "b" };

	// When
	const auto terminated = anpcx::SplitLines("a\n\nb\n");
	const auto unterminated = anpcx::SplitLines("a\n\nb");

	// Then
	EXPECT_EQ(terminated, expected);
	EXPECT_EQ(unterminated, expected);
}
