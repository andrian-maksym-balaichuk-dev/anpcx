#include <TestSupport.h>

#include <application/Distribution.h>
#include <application/ManagedTools.h>
#include <application/SelfService.h>
#include <config/Manifest.h>
#include <core/Hash.h>

#include <chrono>
#include <sstream>
#include <thread>

namespace
{
	namespace fs = std::filesystem;

	class Releases : public anpcx::test::SandboxTest
	{
	protected:
		void SetUp() override
		{
#ifdef _WIN32
			GTEST_SKIP() << "the fixture release is a shell script";
#endif
			SetEnvironment("ANPCX_DATA_DIR", (Root() / "data").string());
		}

		static void Succeeds(const std::vector<std::string>& command)
		{
			const auto code = anpcx::Run({ .arguments = command });
			ASSERT_EQ(code.value_or(-1), 0) << command.front();
		}

		// Packs `directory`'s contents into an archive.
		static void Pack(const fs::path& directory, const fs::path& archive)
		{
			fs::create_directories(archive.parent_path());
			Succeeds({ "tar", "-czf", archive.string(), "-C", directory.string(), "." });
		}

		// The sandbox's path has spaces, which a URL may not.
		static std::string FileUrl(const fs::path& path)
		{
			std::string url{ "file://" };
			for (const auto character : path.string())
			{
				url += (character == ' ') ? std::string{ "%20" } : std::string{ character };
			}
			return url;
		}

		static std::string Digest(const fs::path& file)
		{
			return anpcx::Sha256(anpcx::ReadFile(file).value_or(""));
		}

		// A signed release 9.9.9 whose anpcx only says its version. Returns the public key.
		std::string Publish()
		{
			const auto key = Root() / "key";
			Succeeds({ "ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", key.string() });
			const auto tool = Root() / "build/bin/anpcx";
			anpcx::test::WriteTool(tool, "echo anpcx 9.9.9\n");
			const std::string name{ "anpcx-9.9.9-test.tar.gz" };
			const auto archive = Root() / "releases/v9.9.9" / name;
			Pack(Root() / "build", archive);
			const auto checksum = anpcx::test::Write(archive.string() + ".sha256", Digest(archive) + "  " + name + "\n");
			Succeeds({ "ssh-keygen", "-q", "-Y", "sign", "-f", key.string(), "-n", "anpcx", checksum.string() });
			return anpcx::ReadFile(key.string() + ".pub").value_or("");
		}

		anpcx::SelfInstallation Installation(const std::string& publicKey)
		{
			const auto executable = anpcx::test::WriteTool(Root() / "installed/anpcx", "echo anpcx 0.1.0\n");
			return { .executable = executable,
				     .version = "0.1.0",
				     .platform = "test",
				     .publicKey = publicKey,
				     .releases = FileUrl(Root() / "releases"),
				     .latest = FileUrl(File("latest.json", R"({"tag_name":"v9.9.9"})")) };
		}
	};
}

TEST(Hashing, GivenAStreamWhenHashedThenMatchesTheWholeText)
{
	// Given
	for (const auto size : { 0U, 1U, 63U, 64U, 65535U, 65536U, 70000U })
	{
		const std::string text(size, 'a');
		std::istringstream stream{ text };

		// When
		const auto streamed = anpcx::Sha256(stream);

		// Then
		EXPECT_EQ(streamed, anpcx::Sha256(text)) << size;
	}
}

TEST(ArchiveNames, GivenEntryNamesWhenCheckedThenOnlyContainedOnesPass)
{
	// Given
	for (const auto* const safe : { "bin/clang", "./x", "a..b/c" })
	{
		// When, Then
		EXPECT_TRUE(anpcx::IsSafeEntry(safe)) << safe;
	}
	for (const auto* const unsafe : { "", "/etc/passwd", "../x", "a/../../x", "C:/x", "\\x", "a/..\\x" })
	{
		EXPECT_FALSE(anpcx::IsSafeEntry(unsafe)) << unsafe;
	}
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST(Assets, GivenACatalogWhenSelectingThenTheNewestChecksummedArchiveWins)
{
	// Given
	const auto name = anpcx::AssetName("ninja", "", anpcx::CurrentHost(), anpcx::CurrentArchitecture());
	const auto release = [&](const std::string& tag, const std::string& digest, const bool isPrerelease) {
		return R"({"tag_name":")" + tag + R"(","prerelease":)" + (isPrerelease ? "true" : "false") +
		    R"(,"assets":[{"name":")" + name + R"(","browser_download_url":"u",)" + digest + R"("size":1}]})";
	};
	const auto catalog = "[" + release("v3.0", R"("digest":"sha256:aa",)", true) + "," + release("v2.1", "", false) + "," +
	    release("v2.0", R"("digest":"sha256:bb",)", false) + "," + release("v1.9", R"("digest":"sha256:cc",)", false) + "]";

	// When
	const auto newest = anpcx::SelectAsset(catalog, "ninja", "");
	const auto older = anpcx::SelectAsset(catalog, "ninja", "1");

	// Then
	EXPECT_EQ(newest.value().version, "2.0");
	EXPECT_EQ(newest.value().digest, "bb");
	EXPECT_EQ(older.value().version, "1.9");
	EXPECT_FALSE(anpcx::SelectAsset(catalog, "ninja", "7").has_value());
	EXPECT_FALSE(anpcx::SelectAsset("nonsense", "ninja", "").has_value());
	EXPECT_FALSE(anpcx::SelectAsset(catalog, "rustc", "").has_value());
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Releases, GivenACatalogWhenInstalledThenItIsVerifiedAndCanBeRemoved)
{
	// Given
	anpcx::test::WriteTool(Root() / "build/ninja", "echo 2.0\n");
	const auto archive = Root() / "files/ninja.tar.gz";
	Pack(Root() / "build", archive);
	const auto name = anpcx::AssetName("ninja", "2.0", anpcx::CurrentHost(), anpcx::CurrentArchitecture());
	const auto publish = [&](const std::string& digest) {
		File(
		    "catalog/ninja.json",
		    R"([{"tag_name":"v2.0","assets":[{"name":")" + name + R"(","browser_download_url":")" + FileUrl(archive) +
		        R"(","digest":"sha256:)" + digest + R"("}]}])");
	};
	SetEnvironment("ANPCX_CATALOG_URL", FileUrl(Root() / "catalog"));

	// When: a wrong checksum, then the right one. The fixture is a tar, whatever its published name says.
	publish(std::string(64, '0'));
	const auto refused = anpcx::InstallTool("ninja");
	publish(Digest(archive));
	const auto installed = anpcx::InstallTool("ninja@2");

	// Then
	EXPECT_FALSE(refused.has_value());
	ASSERT_TRUE(installed.has_value()) << installed.error().message;
	EXPECT_EQ(installed->name, "ninja-2.0");
	EXPECT_TRUE(fs::exists(anpcx::ProgramDirectory(*installed) / "ninja"));
	EXPECT_EQ(anpcx::ManagedInstallations().size(), 1);
	EXPECT_FALSE(anpcx::RemoveTool("ninja").has_value());
	EXPECT_FALSE(anpcx::RemoveTool("..@..").has_value());
	EXPECT_TRUE(anpcx::RemoveTool("ninja@2.0").has_value());
	EXPECT_TRUE(anpcx::ManagedInstallations().empty());
}

TEST_F(Releases, GivenSeveralVersionsWhenPathIsBuiltThenTheNewestOfEachToolWins)
{
	// Given
	for (const auto* const name : { "cmake-3.31.0", "cmake-4.0.0", "llvm-21.1.0", "ninja-1.12.1" })
	{
		fs::create_directories(anpcx::DataDirectory() / "toolchains" / name / "bin");
	}

	// When
	const auto directories = anpcx::ManagedProgramDirectories();

	// Then
	ASSERT_EQ(directories.size(), 2);
	EXPECT_EQ(directories.front().parent_path().filename(), "cmake-4.0.0");
	EXPECT_EQ(directories.back().parent_path().filename(), "ninja-1.12.1");
}

TEST_F(Releases, GivenASignedReleaseWhenUpdatedThenItReplacesAndCanBeRolledBack)
{
	// Given
	const auto installation = Installation(Publish());
	const auto content = [&] { return anpcx::ReadFile(installation.executable).value_or(""); };

	// When
	const auto latest = anpcx::LatestVersion(installation);
	const auto updated = anpcx::Update(installation, "9.9.9");
	const auto after = content();
	const auto restored = anpcx::Rollback(installation.executable);

	// Then
	EXPECT_EQ(latest.value_or(""), "9.9.9");
	ASSERT_TRUE(updated.has_value()) << updated.error().message;
	EXPECT_TRUE(after.contains("9.9.9"));
	ASSERT_TRUE(restored.has_value()) << restored.error().message;
	EXPECT_TRUE(content().contains("0.1.0"));
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Releases, GivenAVersionedInstallationWhenUpdatedThenTheProgramStaysAndVersionsSwitch)
{
	// Given
	auto installation = Installation(Publish());
	installation.isVersioned = true;
	const auto stable = installation.executable;
	const auto content = [](const fs::path& program) { return anpcx::ReadFile(program).value_or(""); };
	const auto before = content(stable);

	// When
	const auto updated = anpcx::Update(installation, "9.9.9");
	const auto active = anpcx::ActiveProgram(stable);
	const auto handed = anpcx::HandOver(stable, std::vector<std::string>{ "version" });
	const auto kept = anpcx::HandOver(stable, std::vector<std::string>{ "self", "rollback" });
	const auto restored = anpcx::Rollback(active, true);

	// Then
	ASSERT_TRUE(updated.has_value()) << updated.error().message;
	EXPECT_EQ(content(stable), before);
	EXPECT_NE(active, stable);
	EXPECT_TRUE(content(active).contains("9.9.9"));
	EXPECT_EQ(anpcx::StableProgram(active), stable);
	EXPECT_EQ(handed, 0);
	EXPECT_FALSE(kept.has_value());
	ASSERT_TRUE(restored.has_value()) << restored.error().message;
	EXPECT_EQ(anpcx::ActiveProgram(stable), stable);
}

TEST_F(Releases, GivenAnUpdateStoppedOrDamagedWhenRunThenTheInstalledProgramRuns)
{
	// Given: each state an update can be killed in, and a damaged record
	const auto stable = File("app/anpcx", "installed");
	const auto versions = fs::path{ stable.string() + ".versions" };

	// When, Then
	File((versions / "2.0.0/half").string(), "");
	EXPECT_EQ(anpcx::ActiveProgram(stable), stable) << "copied, not activated";
	for (const auto* const current : { "", "3.0.0", "../..", "2.0.0" })
	{
		File((versions / "current").string(), current);
		EXPECT_EQ(anpcx::ActiveProgram(stable), stable) << current;
	}
	EXPECT_FALSE(anpcx::Rollback(stable, true).has_value());
}

TEST_F(Releases, GivenAReleaseThatCannotBeTrustedWhenUpdatedThenNothingChanges)
{
	// Given
	static_cast<void>(Publish());
	Succeeds({ "ssh-keygen", "-q", "-t", "ed25519", "-N", "", "-f", (Root() / "other").string() });
	const auto foreign = Installation(anpcx::ReadFile(Root() / "other.pub").value_or(""));
	const auto keyless = Installation("");

	// When
	const auto untrusted = anpcx::Update(foreign, "9.9.9");
	const auto keylessUpdate = anpcx::Update(keyless, "9.9.9");
	const auto missing = anpcx::Update(foreign, "1.0.0");
	const auto nothingToRestore = anpcx::Rollback(foreign.executable);

	// Then
	EXPECT_FALSE(untrusted.has_value());
	EXPECT_FALSE(keylessUpdate.has_value());
	EXPECT_FALSE(missing.has_value());
	EXPECT_FALSE(nothingToRestore.has_value());
	EXPECT_TRUE(anpcx::ReadFile(foreign.executable).value_or("").contains("0.1.0"));
}

TEST(Versions, GivenTwoVersionsWhenComparedThenNumbersDecide)
{
	// Given, When, Then
	EXPECT_TRUE(anpcx::IsOlder("0.9.0", "0.10.0"));
	EXPECT_FALSE(anpcx::IsOlder("1.0.0", "1.0.0"));
	EXPECT_FALSE(anpcx::IsOlder("2.0", "1.9.9"));
}

TEST(BuildSettings, GivenAManifestWhenASettingIsAppliedThenOtherLinesStay)
{
	// Given
	const std::string plain{ "[project]\nname = \"a\"\n" };

	// When
	const auto added = anpcx::EditBuildSetting(plain, "jobs", "4");
	const auto replaced = anpcx::EditBuildSetting(added.value_or(""), "jobs", "2");
	const auto inside = anpcx::EditBuildSetting(plain + "[build]\ncache = false\n", "generator", "\"ninja\"");
	const auto broken = anpcx::EditBuildSetting(plain, "jobs", "\"many\"");

	// Then
	EXPECT_TRUE(anpcx::ParseManifest(replaced.value_or("")).has_value());
	EXPECT_TRUE(replaced.value_or("").contains("jobs = 2"));
	EXPECT_TRUE(replaced.value_or("").starts_with(plain));
	EXPECT_EQ(anpcx::ParseManifest(inside.value_or("")).value().generator, "ninja");
	EXPECT_FALSE(broken.has_value());
}

TEST_F(Releases, GivenTheEarlierProgramCannotBeKeptWhenUpdatedThenNothingChanges)
{
	// Given
	const auto installation = Installation(Publish());
	const auto content = [&] { return anpcx::ReadFile(installation.executable).value_or(""); };
	const auto before = content();
	auto previous = installation.executable;
	previous += ".previous";
	fs::create_directories(previous / "occupied");

	// When
	const auto updated = anpcx::Update(installation, "9.9.9");

	// Then
	EXPECT_FALSE(updated.has_value());
	EXPECT_EQ(content(), before);
}

TEST(ArchiveLinks, GivenAListingWhenALinkCouldLeadOutsideThenItIsRefused)
{
	// Given
	const auto check = [](const std::string& names, const std::string& details) {
		return anpcx::CheckEntries(names, details).has_value();
	};

	// When
	const auto inside = check("bin/clang-21\nbin/clang\n", "-rwx bin/clang-21\nlrwx bin/clang -> clang-21\n");
	const auto framework = check("a/Versions/Current\na/x\n", "lrwx a/Versions/Current -> A\n-rw- a/x\n");

	// Then
	EXPECT_TRUE(inside);
	EXPECT_TRUE(framework);
	// Names, then the long listing. The last five: a hard link with data, imitated link markers, and names that differ
	// only in non-ASCII case.
	const std::vector<std::pair<std::string, std::string>> refused{ { "a\na/victim\n", "lrwx a -> /etc\n-rw- a/victim\n" },
		                                                            { "a\n", "lrwx a -> ..\n" },
		                                                            { "a\na/b\n", "lrwx a -> .\nlrwx a/b -> ..\n" },
		                                                            { "c\n", "lrwx c -> a/..\n" },
		                                                            { "A\na/x\n", "lrwx A -> b\n-rw- a/x\n" },
		                                                            { "a\n./a\n", "lrwx a -> b\n-rw- ./a\n" },
		                                                            { "h\n", "hrw- h link to /etc/passwd\n" },
		                                                            { "h\n", "hrw- h link to ../x\n" },
		                                                            { "a\n", "lrwx something else\n" },
		                                                            { "a\nb\n", "-rw- a\n" },
		                                                            { "h\n", "-rw- h link to ../victim\n" },
		                                                            { "L\n", "lrwx L -> x group L -> /etc\n" },
		                                                            { "H\n", "hrw- H link to x group H link to ../victim\n" },
		                                                            { "\xD0\x94\n\xD0\xB4/evil\n",
		                                                              "lrwx \xD0\x94 -> x\n-rw- \xD0\xB4/evil\n" } };
	for (const auto& [names, details] : refused) { EXPECT_FALSE(check(names, details)) << details; }
}

TEST_F(Releases, GivenAnArchiveThatWritesThroughALinkWhenUnpackedThenNothingOutsideChanges)
{
	// Given
	const auto victim = File("canary/victim", "safe");
	fs::create_directories(Root() / "first");
	fs::create_directory_symlink(Root() / "canary", Root() / "first/a");
	File("second/a/victim", "evil");
	const auto archive = Root() / "evil.tar";
	Succeeds({ "tar", "-cf", archive.string(), "-C", (Root() / "first").string(), "a", "-C", (Root() / "second").string(), "a/victim" });

	// When
	const auto unpacked = anpcx::Extract(archive, Root() / "out");

	// Then
	EXPECT_FALSE(unpacked.has_value());
	EXPECT_EQ(anpcx::ReadFile(victim), "safe");
	EXPECT_FALSE(fs::exists(Root() / "out"));
}

TEST_F(Releases, GivenAToolInUseWhenRemovedThenItWaitsForTheUserToFinish)
{
	// Given
	const auto directory = anpcx::DataDirectory() / "toolchains/ninja-1.0";
	fs::create_directories(directory);
	std::thread removal;

	// When
	auto isThereWhileUsed = false;
	{
		const auto held = anpcx::HoldTools();
		ASSERT_TRUE(held.has_value());
		removal = std::thread{ [] { EXPECT_TRUE(anpcx::RemoveTool("ninja@1.0").has_value()); } };
		std::this_thread::sleep_for(std::chrono::milliseconds{ 200 });
		isThereWhileUsed = fs::exists(directory);
	}
	removal.join();

	// Then
	EXPECT_TRUE(isThereWhileUsed);
	EXPECT_FALSE(fs::exists(directory));
}
