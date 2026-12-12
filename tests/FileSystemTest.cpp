#include <TestSupport.h>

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
	if (geteuid() == 0)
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

	// When
	const auto root = anpcx::CacheRoot();

	// Then
	EXPECT_TRUE(root.string().starts_with("/home/someone/")) << root;
	EXPECT_EQ(root.filename(), "anpcx");
}

TEST_F(FileSystem, GivenALockFileThatCannotBeOpenedWhenLockedThenSaysSo)
{
	// Given
	const auto path = Root() / "absent/lock";

	// When
	const anpcx::FileLock lock{ path };

	// Then
	EXPECT_FALSE(lock.IsLocked());
	EXPECT_FALSE(fs::exists(path));
}

TEST_F(FileSystem, GivenASharedLockWhenSharedAgainThenBothHoldIt)
{
	// Given
	const auto path = Root() / "lock";
	const anpcx::FileLock first{ path, anpcx::FileLock::Mode::Shared };

	// When
	const anpcx::FileLock second{ path, anpcx::FileLock::Mode::Shared };

	// Then
	EXPECT_TRUE(first.IsLocked());
	EXPECT_TRUE(second.IsLocked());
}
