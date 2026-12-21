#include <TestSupport.h>

#include <artifact/Cache.h>

namespace
{
	namespace fs = std::filesystem;

	class FileSystem : public anpcx::test::SandboxTest
	{};
}

TEST_F(FileSystem, GivenUnchangedContentWhenWrittenThenTheFileIsNotTouched)
{
	// Given
	const auto file = File("a/b.txt", "same");
	const auto before = fs::last_write_time(file);

	// When
	const auto written = anpcx::WriteFile(file, "same");

	// Then
	EXPECT_TRUE(written.has_value());
	EXPECT_EQ(fs::last_write_time(file), before);
	EXPECT_EQ(anpcx::ReadFile(file), "same");
	EXPECT_FALSE(anpcx::ReadFile(Root()).has_value());
}

TEST_F(FileSystem, GivenUnwritableTargetsWhenWrittenThenFails)
{
	// Given
	if (anpcx::test::IgnoresPermissions())
	{
		GTEST_SKIP() << "root ignores file permissions";
	}
	fs::create_directories(Root() / "directory/child");
	fs::create_directories(Root() / "locked");
	fs::permissions(Root() / "locked", fs::perms::owner_read | fs::perms::owner_exec);

	// When
	const auto overDirectory = anpcx::WriteFile(Root() / "directory", "x");
	const auto insideLocked = anpcx::WriteFile(Root() / "locked/file", "x");

	// Then
	EXPECT_FALSE(overDirectory.has_value());
	EXPECT_FALSE(insideLocked.has_value());
	EXPECT_FALSE(anpcx::IsWritable(Root() / "locked"));
}

TEST_F(FileSystem, GivenAToolWhenStampedThenTheStampFollowsItsContent)
{
	// Given
	const auto tool = File("tool", "1");
	const auto before = anpcx::FileStamp(tool);

	// When
	File("tool", "22");

	// Then
	EXPECT_NE(anpcx::FileStamp(tool), before);
	EXPECT_TRUE(anpcx::FileStamp(Root() / "absent").ends_with(":missing"));
}

TEST_F(FileSystem, GivenNoOverrideWhenAskedForTheCacheThenUsesTheUserDirectory)
{
	// Given
	SetEnvironment("ANPCX_CACHE_DIR", std::nullopt);
	SetEnvironment("HOME", "/home/someone");
	SetEnvironment("LOCALAPPDATA", "/home/someone"); // what Windows reads

	// When
	const auto root = anpcx::CacheRoot();

	// Then
	EXPECT_TRUE(root.generic_string().starts_with("/home/someone/")) << root;
	EXPECT_EQ(root.filename(), "anpcx");
}

TEST_F(FileSystem, GivenALockFileThatCannotBeOpenedWhenLockedThenSaysSo)
{
	// Given
	const auto path = Root() / "absent/lock";

	// When
	const auto lock = anpcx::FileLock::Acquire(path);

	// Then
	EXPECT_FALSE(lock.has_value());
	EXPECT_FALSE(fs::exists(path));
}

TEST_F(FileSystem, GivenASharedLockWhenSharedAgainThenBothHoldIt)
{
	// Given
	const auto path = Root() / "lock";
	const auto first = anpcx::FileLock::Acquire(path, anpcx::FileLock::Mode::Shared);

	// When
	auto second = anpcx::FileLock::Acquire(path, anpcx::FileLock::Mode::Shared);

	// Then
	EXPECT_TRUE(first.has_value());
	EXPECT_TRUE(second.has_value());
}

TEST_F(FileSystem, GivenALeftoverTemporaryOfTheSameProcessWhenWrittenThenStillSucceeds)
{
	// Given
	const auto path = Root() / "file";
	fs::create_directories(path.string() + ".tmp" + std::to_string(anpcx::ProcessId()));

	// When
	const auto written = anpcx::WriteFile(path, "content");

	// Then
	EXPECT_TRUE(written.has_value());
}

TEST_F(FileSystem, GivenTwoLocksWhenOneIsMovedIntoTheOtherThenItStaysHeldOnce)
{
	// Given
	auto first = anpcx::FileLock::Acquire(Root() / "first");
	auto second = anpcx::FileLock::Acquire(Root() / "second");

	// When
	*first = std::move(*second);

	// Then
	EXPECT_TRUE(first.has_value());
}

TEST_F(FileSystem, GivenAMarkedFileWhenItGrowsOrIsRewrittenThenOnlyAppendedBytesAreRead)
{
	// Given
	const auto log = File("steps.log", "one\n");
	const auto mark = anpcx::MarkEnd(log);
	const auto absent = anpcx::MarkEnd(Root() / "none");

	// When
	File("steps.log", "one\ntwo\n");
	const auto grown = anpcx::ReadAppended(log, mark);
	const auto created = anpcx::ReadAppended(log, absent);
	File("steps.log", "new\n");
	const auto rewritten = anpcx::ReadAppended(log, mark);

	// Then
	EXPECT_EQ(grown, "two\n");
	EXPECT_EQ(created, "one\ntwo\n");
	EXPECT_FALSE(rewritten.has_value());
	EXPECT_EQ(anpcx::ReadMarked(mark), "one\n");
	EXPECT_EQ(anpcx::ReadAppended(Root() / "none", absent), "");
	EXPECT_FALSE(anpcx::ReadAppended(Root() / "none", mark).has_value());
}

TEST_F(FileSystem, GivenAMarkerWithAStarWhenLookedForThenAnyFileOfThatExtensionMatches)
{
	// Given
	File("app.pro", "");

	// When / Then
	EXPECT_TRUE(anpcx::HasFile(Root(), "*.pro"));
	EXPECT_TRUE(anpcx::HasFile(Root(), "app.pro"));
	EXPECT_FALSE(anpcx::HasFile(Root(), "*.sln"));
	EXPECT_FALSE(anpcx::HasFile(Root() / "absent", "*.pro"));
}
