#include <generator/generators/ninja/NinjaLog.h>

#include <gtest/gtest.h>

#include <string>

TEST(NinjaLog, GivenTwoLogsWhenComparedThenReturnsOnlyNewSteps)
{
	// Given
	const std::string before{ "# ninja log v7\n0\t10\t1\ta.o\th\n" };
	const auto after = before + "\n5\t30\t2\tb.o\th\nbroken\n";

	// When
	const auto steps = anpcx::NewNinjaSteps(before, after);

	// Then
	ASSERT_EQ(steps.size(), 1U);
	EXPECT_EQ(steps.front().output, "b.o");
	EXPECT_EQ(steps.front().duration.count(), 25);
}
