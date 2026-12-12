#include <anpcx/core/NinjaLog.h>

#include <gtest/gtest.h>

TEST(NinjaLog, GivenTwoLogsWhenComparedThenReturnsOnlyNewSteps)
{
	const auto steps =
	    Anpcx::NewNinjaSteps("# ninja log v7\n0\t10\t1\ta.o\th\n", "# ninja log v7\n0\t10\t1\ta.o\th\n5\t30\t2\tb.o\th\n");

	ASSERT_EQ(steps.size(), 1U);
	EXPECT_EQ(steps.front().output, "b.o");
	EXPECT_EQ(steps.front().milliseconds, 25);
}
