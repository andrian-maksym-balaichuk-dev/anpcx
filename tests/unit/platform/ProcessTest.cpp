#include <TestSupport.h>

// Drives a POSIX shell, signals and descriptor limits; the Windows layer has CommandLineTest.
#ifndef _WIN32

#include <csignal>
#include <sys/resource.h>

namespace
{
	class Process : public anpcx::test::SandboxTest
	{};
}

TEST_F(Process, GivenACommandWhenRunThenPassesArgumentsEnvironmentAndExitCode)
{
	// Given
	std::string output;
	const anpcx::Command command{ .arguments = { "sh", "-c", "echo \"$1 $EXTRA\"; exit 3", "sh", "a b" },
		                          .environment = { { "EXTRA", "set" } },
		                          .capture = &output };

	// When
	const auto status = anpcx::Run(command);

	// Then
	EXPECT_EQ(status, 3);
	EXPECT_EQ(output, "a b set\n");
}

TEST_F(Process, GivenStdoutRedirectionWhenRunThenNothingReachesStdout)
{
	// Given
	testing::internal::CaptureStdout();
	testing::internal::CaptureStderr();

	// When
	const auto status = anpcx::Run({ .arguments = { "echo", "quiet" }, .output = anpcx::OutputRouting::Stderr });

	// Then
	EXPECT_EQ(testing::internal::GetCapturedStdout(), "");
	EXPECT_EQ(testing::internal::GetCapturedStderr(), "quiet\n");
	EXPECT_EQ(status, 0);
}

TEST_F(Process, GivenASignalWhenTheProgramDiesThenReportsItInTheExitCode)
{
	// Given
	const anpcx::Command command{ .arguments = { "sh", "-c", "kill -TERM $$" } };

	// When
	const auto status = anpcx::Run(command);

	// Then
	EXPECT_EQ(status, 128 + SIGTERM);
}

TEST_F(Process, GivenAMissingProgramWhenRunThenFails)
{
	// Given
	std::string output;

	// When
	const auto direct = anpcx::Run({ .arguments = { "anpcx-no-such-tool" } });
	const auto captured = anpcx::Run({ .arguments = { "anpcx-no-such-tool" }, .capture = &output });

	// Then
	EXPECT_FALSE(direct.has_value());
	EXPECT_FALSE(captured.has_value());
}

TEST_F(Process, GivenNoFreeDescriptorsWhenCapturingThenFails)
{
	// Given
	rlimit previous{};
	getrlimit(RLIMIT_NOFILE, &previous);
	const rlimit none{ .rlim_cur = 3, .rlim_max = previous.rlim_max };
	std::string output;
	setrlimit(RLIMIT_NOFILE, &none);

	// When
	const auto status = anpcx::Run({ .arguments = { "true" }, .capture = &output });
	setrlimit(RLIMIT_NOFILE, &previous);

	// Then
	EXPECT_FALSE(status.has_value());
}

TEST_F(Process, GivenIgnoredChildrenWhenWaitingThenFails)
{
	// Given
	const auto previous = std::signal(SIGCHLD, SIG_IGN);

	// When
	const auto status = anpcx::Run({ .arguments = { "true" } });
	std::signal(SIGCHLD, previous);

	// Then
	EXPECT_FALSE(status.has_value());
}

TEST_F(Process, GivenTheSearchPathWhenLookingUpThenFindsExecutablesOnly)
{
	// Given
	const auto tool = Tool("anpcx-tool", "exit 0\n");
	File("tools/plain", "not executable");

	// When
	const auto found = anpcx::Which("anpcx-tool");

	// Then
	EXPECT_EQ(found, tool);
	EXPECT_EQ(anpcx::Which(tool.string()), tool);
	EXPECT_FALSE(anpcx::Which("./somewhere").has_value());
	EXPECT_FALSE(anpcx::Which((Root() / "tools/plain").string()).has_value());
	EXPECT_FALSE(anpcx::Which((Root() / "tools").string()).has_value()) << "a directory";
	EXPECT_FALSE(anpcx::Which("plain").has_value());
}

TEST_F(Process, GivenVariablesWhenQueriedThenReturnsValuesByNameAndPrefix)
{
	// Given
	SetEnvironment("ANPCXTEST_A", "1");
	SetEnvironment("ANPCXTEST_B", std::nullopt);

	// When
	const auto found = anpcx::EnvironmentWithPrefix("ANPCXTEST_");

	// Then
	EXPECT_EQ(found, (anpcx::Environment{ { "ANPCXTEST_A", "1" } }));
	EXPECT_EQ(anpcx::GetEnvironment("ANPCXTEST_B"), "");
	EXPECT_GT(anpcx::PeakChildMemoryKib(), -1);
}

#endif
