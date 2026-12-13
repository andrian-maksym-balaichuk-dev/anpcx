#include <TestSupport.h>

// Drives a POSIX shell, signals and descriptor limits; the Windows layer has its own tests below.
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

#else

#include <platform/windows/Windows.h>

#include <thread>

namespace
{
	namespace fs = std::filesystem;

	class WindowsProcess : public anpcx::test::SandboxTest
	{};
}

TEST_F(WindowsProcess, GivenUnicodeTextWhenRunThenTheChildGetsItUnchanged)
{
	// Given
	const std::string text{ "\xC3\xA9\xE2\x82\xAC\xF0\x9F\x98\x80" }; // é€😀
	std::string output;

	// When
	const auto status = anpcx::Run(
	    { .arguments = { "cmd", "/u", "/c", "echo", "%EXTRA%" + text }, .environment = { { "EXTRA", text } }, .capture = &output });

	// Then
	const auto expected = anpcx::Widen(text + text + "\r\n");
	EXPECT_EQ(status, 0);
	EXPECT_EQ(output, std::string(reinterpret_cast<const char*>(expected.data()), expected.size() * sizeof(wchar_t)));
}

TEST_F(WindowsProcess, GivenAnExitCodeWhenRunThenReportsIt)
{
	// Given
	const anpcx::Command command{ .arguments = { "cmd", "/c", "exit", "3" } };

	// When
	const auto status = anpcx::Run(command);

	// Then
	EXPECT_EQ(status, 3);
	EXPECT_GT(anpcx::PeakChildMemoryKib(), 0);
}

TEST_F(WindowsProcess, GivenNothingToRunWhenRunThenFails)
{
	// Given
	const auto batch = File("tool.bat", "exit 0\n");
	const auto broken = File("broken.exe", "not a program");

	// When
	const auto missing = anpcx::Run({ .arguments = { "anpcx-no-such-tool" } });
	const auto script = anpcx::Run({ .arguments = { batch.string() } });
	const auto invalid = anpcx::Run({ .arguments = { broken.string() } });

	// Then
	EXPECT_FALSE(missing.has_value());
	EXPECT_FALSE(script.has_value());
	EXPECT_FALSE(invalid.has_value());
	EXPECT_FALSE(anpcx::Which(Root().string()).has_value()) << "a directory";
}

TEST_F(WindowsProcess, GivenAVariableWhenQueriedThenItsNameIsNotCaseSensitive)
{
	if (GetACP() != CP_UTF8)
	{
		GTEST_SKIP() << "the test sets the variable in the code page, and only builds with the manifest use UTF-8";
	}
	// Given
	SetEnvironment("ANPCXTEST_A", "\xC3\xA9");

	// When
	const auto value = anpcx::GetEnvironment("anpcxtest_a");

	// Then
	EXPECT_EQ(value, "\xC3\xA9");
	EXPECT_EQ(anpcx::GetEnvironment("ANPCXTEST_B"), "");
	EXPECT_EQ(anpcx::EnvironmentWithPrefix("ANPCXTEST_"), (anpcx::Environment{ { "ANPCXTEST_A", "\xC3\xA9" } }));
}

TEST_F(WindowsProcess, GivenARunningProgramWhenReplacedThenTheNewOneIsInPlace)
{
	// Given
	const auto program = Root() / "waits.exe";
	fs::copy_file(*anpcx::Which("cmd"), program);
	const auto replacement = File("new.exe", "new");
	HANDLE read{ nullptr };
	HANDLE write{ nullptr };
	ASSERT_NE(CreatePipe(&read, &write, nullptr, 0), 0);
	const anpcx::UniqueHandle input{ read };
	anpcx::UniqueHandle keepsItWaiting{ write };
	SetHandleInformation(read, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
	const auto previous = GetStdHandle(STD_INPUT_HANDLE);
	SetStdHandle(STD_INPUT_HANDLE, read);
	std::string output;
	std::jthread running{ [&] {
		static_cast<void>(anpcx::Run({ .arguments = { program.string() }, .capture = &output }));
	} };
	// A running program cannot be opened for writing.
	const auto isRunning = [&] {
		return anpcx::OwnFile(CreateFileW(program.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr)) == nullptr;
	};
	for (auto attempt = 0; (attempt < 500) && !isRunning(); ++attempt) { Sleep(10); }
	ASSERT_TRUE(isRunning());

	// When
	const auto error = anpcx::MoveOver(replacement, program);
	keepsItWaiting.reset();
	running.join();
	SetStdHandle(STD_INPUT_HANDLE, previous);

	// Then
	EXPECT_FALSE(error) << error.message();
	EXPECT_EQ(anpcx::ReadFile(program), "new");
}

TEST_F(WindowsProcess, GivenNoVariableWhenAskedForTheCacheThenWindowsIsAsked)
{
	// Given
	SetEnvironment("LOCALAPPDATA", std::nullopt);

	// When
	const auto directory = anpcx::UserCacheDirectory();

	// Then
	EXPECT_TRUE(fs::is_directory(directory)) << directory;
}

#endif
