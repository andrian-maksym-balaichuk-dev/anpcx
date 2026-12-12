#include <TestSupport.h>

#include <package/providers/conan/Conan.h>

namespace
{
	namespace fs = std::filesystem;

	class Conan : public anpcx::test::ConanSandboxTest
	{
	protected:
		anpcx::DependencyRequest Request(const std::string& conanfile = "conanfile.txt", const std::string& recipe = "[requires]\ndemo/1.0\n")
		{
			return { .conanfile = File("project/" + conanfile, recipe),
				     .output = Root() / "project/deps",
				     .lockfile = Root() / "project/anpcx.lock",
				     .buildType = "Release",
				     .standard = 20,
				     .isWritingLock = true };
		}
	};

	class UnshareableRecipe : public Conan, public ::testing::WithParamInterface<std::pair<const char*, const char*>>
	{};
}

TEST_F(Conan, GivenAnUnchangedRequestWhenInstalledAgainThenConanDoesNotRun)
{
	// Given
	const auto request = Request();
	const auto first = anpcx::InstallDependencies(request);

	// When
	const auto second = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value()) << second.error().message;
	EXPECT_TRUE(first->isFreshInstall);
	EXPECT_FALSE(second->isFreshInstall);
	EXPECT_EQ(CallCount(), 1);
	EXPECT_EQ(second->direct.at(0).target, "demo::demo");
	EXPECT_TRUE(fs::exists(request.lockfile));
}

TEST_F(Conan, GivenASecondProjectWithTheSameRecipeWhenInstalledThenSharesTheEnvironment)
{
	// Given
	auto request = Request();
	const auto first = anpcx::InstallDependencies(request);
	request.lockfile = Root() / "other/anpcx.lock";

	// When
	const auto second = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(second.has_value());
	EXPECT_EQ(second->toolchain, first->toolchain);
	EXPECT_EQ(CallCount(), 1);
	EXPECT_EQ(anpcx::ReadFile(request.lockfile), anpcx::ReadFile(Root() / "project/anpcx.lock"));
}

TEST_F(Conan, GivenARefreshOrAMissingPackageWhenInstalledThenConanRunsAgain)
{
	// Given
	auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	request.isForced = true;
	const auto forced = anpcx::InstallDependencies(request);
	request.isForced = false;
	fs::remove_all(Root() / "package");
	const auto missing = anpcx::InstallDependencies(request);

	// Then
	EXPECT_TRUE(forced.has_value());
	EXPECT_TRUE(missing.has_value());
	EXPECT_EQ(CallCount(), 3);
}

TEST_F(Conan, GivenChangedConanConfigurationWhenInstalledThenConanRunsAgain)
{
	// Given
	const auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	File("home/extensions/plugins/x.py", "1");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());
	SetEnvironment("CONAN_SOMETHING", "1");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 3);
}

TEST_P(UnshareableRecipe, GivenInputsThatCannotBeTrackedWhenInstalledTwiceThenConanRunsTwice)
{
	// Given
	const auto [name, profile] = GetParam();
	File("home/profiles/default", profile);
	const std::string layout{ (*profile == '\0') ? "[layout]\ncmake_layout\n" : "" };
	const auto request = Request(name, "[requires]\ndemo/1.0\n" + layout);

	// When
	const auto first = anpcx::InstallDependencies(request);
	const auto second = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(first.has_value() && second.has_value());
	EXPECT_EQ(CallCount(), 2);
}

INSTANTIATE_TEST_SUITE_P(
    Conan,
    UnshareableRecipe,
    ::testing::Values(
        std::pair{ "conanfile.py", "" },
        std::pair{ "conanfile.txt", "" },
        std::pair{ "conanfile.txt", "{{ os.getenv('X') }}" },
        std::pair{ "conanfile.txt", "{% set a = 1 %}" },
        std::pair{ "conanfile.txt", "include(other)" }));

TEST_F(Conan, GivenPackagePropertiesWhenInstalledThenUsesTheirCMakeNames)
{
	// Given
	SetEnvironment("FAKE_PROPERTIES", R"({"cmake_file_name":"Demo","cmake_target_name":"Demo::all"})");

	// When
	const auto dependencies = anpcx::InstallDependencies(Request());

	// Then
	ASSERT_TRUE(dependencies.has_value());
	EXPECT_EQ(dependencies->direct.at(0).findName, "Demo");
	EXPECT_EQ(dependencies->direct.at(0).target, "Demo::all");
}

TEST_F(Conan, GivenLockedAndOfflineRequestsWhenInstalledThenPassesThemToConan)
{
	// Given
	auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	request.isLocked = true;
	request.isOffline = true;
	request.standard = 0;
	const auto locked = anpcx::InstallDependencies(request);
	const auto calls = anpcx::ReadFile(Calls()).value_or("");

	// Then
	EXPECT_TRUE(locked.has_value());
	EXPECT_TRUE(calls.contains("--no-remote"));
	EXPECT_TRUE(calls.contains("--lockfile="));
}

TEST_F(Conan, GivenNoLockfileWhenLockedThenFails)
{
	// Given
	auto request = Request();
	request.isLocked = true;

	// When
	const auto dependencies = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(dependencies.has_value());
	EXPECT_TRUE(dependencies.error().message.contains("--locked"));
}

TEST_F(Conan, GivenConanFailuresWhenInstalledThenReportsEach)
{
	// Given
	const auto request = Request();

	// When
	SetEnvironment("FAKE_FAIL", "1");
	const auto failed = anpcx::InstallDependencies(request);
	SetEnvironment("FAKE_FAIL", std::nullopt);
	SetEnvironment("FAKE_GARBAGE", "1");
	const auto garbage = anpcx::InstallDependencies(request);
	SetEnvironment("FAKE_GARBAGE", std::nullopt);
	SetEnvironment("FAKE_NO_FILES", "1");
	const auto incomplete = anpcx::InstallDependencies(request);

	// Then
	EXPECT_FALSE(failed.has_value());
	EXPECT_FALSE(garbage.has_value());
	EXPECT_FALSE(incomplete.has_value());
}

TEST_F(Conan, GivenAnUnreadableRecipeOrCacheWhenInstalledThenFails)
{
	// Given
	auto request = Request();
	File("cache/envs", "a file where a directory belongs");

	// When
	const auto blocked = anpcx::InstallDependencies(request);
	request.conanfile = Root() / "absent";
	const auto absent = anpcx::InstallDependencies(request);

	// Then
	EXPECT_FALSE(blocked.has_value());
	EXPECT_FALSE(absent.has_value());
}

TEST_F(Conan, GivenNoProfileOrNoConanWhenUsedThenExplainsWhatToDo)
{
	// Given
	const auto request = Request();
	fs::remove(Root() / "home/profiles/default");

	// When
	const auto noProfile = anpcx::InstallDependencies(request);
	SetEnvironment("PATH", Root().string());
	SetEnvironment("CONAN_HOME", std::nullopt);
	const auto noConan = anpcx::LockDependencies(request, true);

	// Then
	ASSERT_FALSE(noProfile.has_value());
	EXPECT_TRUE(noProfile.error().message.contains("conan profile detect"));
	ASSERT_FALSE(noConan.has_value());
	EXPECT_TRUE(noConan.error().message.contains("Conan 2"));
}

TEST_F(Conan, GivenAnExistingLockWhenLockedAgainThenKeepsPinsUnlessUpdating)
{
	// Given
	const auto request = Request();
	ASSERT_TRUE(anpcx::LockDependencies(request, true).has_value());

	// When
	ASSERT_TRUE(anpcx::LockDependencies(request, true).has_value());
	const auto kept = anpcx::ReadFile(Calls()).value_or("");
	ASSERT_TRUE(anpcx::LockDependencies(request, false).has_value());
	const auto updated = anpcx::ReadFile(Calls()).value_or("").substr(kept.size());

	// Then
	EXPECT_TRUE(kept.contains("--lockfile-partial"));
	EXPECT_TRUE(updated.contains("--update"));
	EXPECT_FALSE(updated.contains("--lockfile-partial"));
}

TEST_F(Conan, GivenAFailingLockWhenLockedThenFails)
{
	// Given
	SetEnvironment("FAKE_FAIL", "1");

	// When
	const auto locked = anpcx::LockDependencies(Request(), true);

	// Then
	EXPECT_FALSE(locked.has_value());
}

TEST_F(Conan, GivenDeletedGeneratorFilesWhenInstalledAgainThenConanRunsAgain)
{
	// Given
	const auto request = Request();
	const auto first = anpcx::InstallDependencies(request);

	// When
	fs::remove(first->makeDependencies);
	const auto second = anpcx::InstallDependencies(request);
	fs::remove(second->toolchain);
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 3);
}

TEST_F(Conan, GivenCompiledPythonFilesInTheExtensionsWhenInstalledThenTheyAreIgnored)
{
	// Given
	const auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	File("home/extensions/plugins/x.pyc", "bytecode");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 1);
}

TEST_F(Conan, GivenARecipeThatNamesItsGeneratorWhenInstalledThenItIsNotRequestedTwice)
{
	// Given
	const auto request = Request("conanfile.txt", "[requires]\ndemo/1.0\n[generators]\nMakeDeps\n");

	// When
	const auto dependencies = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(dependencies.has_value()) << dependencies.error().message;
	EXPECT_FALSE(anpcx::ReadFile(Calls()).value_or("").contains("-g MakeDeps"));
}

TEST_F(Conan, GivenOfflineWhenUpdatingThenConanIsNotAskedToUpdate)
{
	// Given
	auto request = Request();
	request.isOffline = true;

	// When
	const auto locked = anpcx::LockDependencies(request, false);

	// Then
	ASSERT_TRUE(locked.has_value()) << locked.error().message;
	EXPECT_FALSE(anpcx::ReadFile(Calls()).value_or("").contains("--update"));
}

TEST_F(Conan, GivenAForcedInstallWhenAnEarlierEnvironmentIsInUseThenItsFilesStay)
{
	// Given
	auto request = Request();
	request.isWritingLock = false; // both installs then describe the same environment
	const auto first = anpcx::InstallDependencies(request);

	// When
	request.isForced = true;
	const auto second = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(second.has_value()) << second.error().message;
	EXPECT_NE(second->toolchain, first->toolchain);
	EXPECT_TRUE(fs::exists(first->toolchain));
}

TEST_F(Conan, GivenADamagedRecordWhenInstalledAgainThenConanRunsAgain)
{
	// Given
	const auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());
	for (const auto& entry : fs::directory_iterator{ Root() / "cache/envs" })
	{
		if (entry.path().extension() == ".json")
		{
			File("cache/envs/" + entry.path().filename().string(), R"({"toolchain": 1})");
		}
	}

	// When
	const auto again = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(again.has_value()) << again.error().message;
	EXPECT_EQ(CallCount(), 2);
}

TEST_F(Conan, GivenAnUnusableEnvironmentLockWhenInstalledThenFails)
{
	// Given
	auto request = Request();
	request.isWritingLock = false;
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());
	for (const auto& entry : fs::directory_iterator{ Root() / "cache/envs" })
	{
		if (entry.path().extension() == ".lock")
		{
			fs::remove(entry.path());
			fs::create_directory(entry.path()); // a directory cannot be opened for locking
		}
	}

	// When
	const auto again = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(again.has_value());
	EXPECT_TRUE(again.error().message.contains("cannot lock"));
}

TEST_F(Conan, GivenAReplacedCompilerWhenInstalledAgainThenConanRunsAgain)
{
	// Given
	SetEnvironment("CXX", Tool("chosen-c++", "true\n").string());
	const auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	Tool("chosen-c++", "true # upgraded\n");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 2);
}

TEST_F(Conan, GivenAModifiedGeneratorFileWhenInstalledAgainThenConanRunsAgain)
{
	// Given
	const auto request = Request();
	const auto first = anpcx::InstallDependencies(request);
	ASSERT_TRUE(first.has_value()) << first.error().message;

	// When
	File(fs::relative(first->makeDependencies, Root()).string(), "tampered");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 2);
}

TEST_F(Conan, GivenAChangedPackageManifestWhenInstalledAgainThenConanRunsAgain)
{
	// Given
	File("package/conanmanifest.txt", "1");
	const auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	File("package/conanmanifest.txt", "22");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 2);
}

TEST_F(Conan, GivenACrossBuildForMesonWhenInstalledThenReturnsTheCrossFile)
{
	// Given
	SetEnvironment("FAKE_MESON", "cross");
	auto request = Request();
	request.isMeson = true;

	// When
	const auto installed = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(installed.has_value()) << installed.error().message;
	EXPECT_EQ(installed->toolchain.filename(), "conan_meson_cross.ini");
}
