#include <TestSupport.h>

#include <package/providers/conan/Compatibility.h>
#include <package/providers/conan/Conan.h>
#include <package/providers/conan/Conflict.h>
#include <package/providers/conan/Graph.h>

namespace
{
	namespace fs = std::filesystem;

	class Conan : public anpcx::test::ConanSandboxTest
	{
	protected:
		anpcx::PrepareRequest Request(const std::string& conanfile = "conanfile.txt", const std::string& recipe = "[requires]\ndemo/1.0\n")
		{
			return { .source = anpcx::NativeManifest{ File("project/" + conanfile, recipe) },
				     .output = Root() / "project/deps",
				     .lockfile = Root() / "project/anpcx.lock",
				     .buildType = anpcx::BuildType::Release,
				     .standard = anpcx::CppStandard::Cpp20,
				     .lockWrite = anpcx::LockWrite::Record };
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
	EXPECT_EQ(first->status, anpcx::EnvironmentStatus::Installed);
	EXPECT_EQ(second->status, anpcx::EnvironmentStatus::Reused);
	EXPECT_EQ(CallCount(), 1);
	EXPECT_EQ(second->targets.at(0).target, "demo::demo");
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
	EXPECT_EQ(anpcx::test::Toolchain(*second), anpcx::test::Toolchain(*first));
	EXPECT_EQ(CallCount(), 1);
	EXPECT_EQ(anpcx::ReadFile(request.lockfile), anpcx::ReadFile(Root() / "project/anpcx.lock"));
}

TEST_F(Conan, GivenARefreshOrAMissingPackageWhenInstalledThenConanRunsAgain)
{
	// Given
	auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	request.reuse = anpcx::ReusePolicy::Refresh;
	const auto forced = anpcx::InstallDependencies(request);
	request.reuse = anpcx::ReusePolicy::Reuse;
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
	EXPECT_EQ(dependencies->targets.at(0).findName, "Demo");
	EXPECT_EQ(dependencies->targets.at(0).target, "Demo::all");
}

TEST_F(Conan, GivenLockedAndOfflineRequestsWhenInstalledThenPassesThemToConan)
{
	// Given
	auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	request.lockPolicy = anpcx::LockPolicy::Locked;
	request.network = anpcx::NetworkPolicy::Offline;
	request.standard = anpcx::CppStandard::Unspecified;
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
	request.lockPolicy = anpcx::LockPolicy::Locked;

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
	request.source = anpcx::NativeManifest{ Root() / "absent" };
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
	SetEnvironment("FAKE_NO_FILES", "1");

	// When
	const auto noProfile = anpcx::InstallDependencies(request);
	SetEnvironment("PATH", Root().string());
	SetEnvironment("CONAN_HOME", std::nullopt);
	const auto noConan = anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Keep });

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
	ASSERT_TRUE(anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Keep }).has_value());

	// When
	ASSERT_TRUE(anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Keep }).has_value());
	const auto kept = anpcx::ReadFile(Calls()).value_or("");
	ASSERT_TRUE(anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Resolve }).has_value());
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
	const auto locked = anpcx::LockDependencies({ .prepare = Request(), .pins = anpcx::PinPolicy::Keep });

	// Then
	EXPECT_FALSE(locked.has_value());
}

TEST_F(Conan, GivenDeletedGeneratorFilesWhenInstalledAgainThenConanRunsAgain)
{
	// Given
	const auto request = Request();
	const auto first = anpcx::InstallDependencies(request);
	ASSERT_TRUE(first.has_value()) << first.error().message;

	// When
	fs::remove(anpcx::test::Toolchain(*first).parent_path() / "conandeps.mk");
	const auto second = anpcx::InstallDependencies(request);
	ASSERT_TRUE(second.has_value()) << second.error().message;
	fs::remove(anpcx::test::Toolchain(*second));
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
	request.network = anpcx::NetworkPolicy::Offline;

	// When
	const auto locked = anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Resolve });

	// Then
	ASSERT_TRUE(locked.has_value()) << locked.error().message;
	EXPECT_FALSE(anpcx::ReadFile(Calls()).value_or("").contains("--update"));
}

TEST_F(Conan, GivenAForcedInstallWhenAnEarlierEnvironmentIsInUseThenItsFilesStay)
{
	// Given
	auto request = Request();
	request.lockWrite = anpcx::LockWrite::Keep; // both installs then describe the same environment
	const auto first = anpcx::InstallDependencies(request);

	// When
	request.reuse = anpcx::ReusePolicy::Refresh;
	const auto second = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(second.has_value()) << second.error().message;
	EXPECT_NE(anpcx::test::Toolchain(*second), anpcx::test::Toolchain(*first));
	EXPECT_TRUE(fs::exists(anpcx::test::Toolchain(*first)));
}

TEST_F(Conan, GivenRepeatedRefreshesPastRetentionWhenInstalledThenOnlyTheCurrentEnvironmentStays)
{
	// Given
	SetEnvironment("ANPCX_ENV_RETENTION_DAYS", "0");
	auto request = Request();
	request.lockWrite = anpcx::LockWrite::Keep;
	const auto first = anpcx::InstallDependencies(request);
	request.reuse = anpcx::ReusePolicy::Refresh;

	// When
	const auto second = anpcx::InstallDependencies(request);
	const auto third = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(third.has_value()) << third.error().message;
	EXPECT_TRUE(fs::exists(anpcx::test::Toolchain(*third)));
	const auto directories = std::ranges::count_if(fs::directory_iterator{ Root() / "cache/envs/generators" },
	                                               [](const auto& entry) { return entry.is_directory(); });
	EXPECT_EQ(directories, 1);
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
	request.lockWrite = anpcx::LockWrite::Keep;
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
	File(fs::relative(anpcx::test::Toolchain(*first).parent_path() / "conandeps.mk", Root()).string(), "tampered");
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
	request.integration = anpcx::MachineFileRequest{};

	// When
	const auto installed = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(installed.has_value()) << installed.error().message;
	const auto* const machine = std::get_if<anpcx::MachineFile>(&installed->integration);
	ASSERT_NE(machine, nullptr);
	EXPECT_EQ(machine->path.filename(), "conan_meson_cross.ini");
	EXPECT_EQ(machine->kind, anpcx::MachineKind::Cross);
}

TEST_F(Conan, GivenAUserToolchainWhenItsContentChangesOrIncludesThenConanRunsAgain)
{
	// Given
	auto request = Request();
	const auto toolchain = File("mine.cmake", "set(A 1)\n");
	request.integration = anpcx::ToolchainRequest{ .user = toolchain };
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// When
	File("mine.cmake", "set(A 2)\n");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());
	File("mine.cmake", "include(other.cmake)\n");
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());

	// Then
	EXPECT_EQ(CallCount(), 4);
}

TEST_F(Conan, GivenAnInstallThatWasKilledWhenInstalledAgainThenItsDirectoryIsReplaced)
{
	// Given
	const auto request = Request();
	const auto first = anpcx::InstallDependencies(request);
	ASSERT_TRUE(first.has_value()) << first.error().message;
	const auto directory = anpcx::test::Toolchain(*first).parent_path();
	for (const auto& entry : fs::directory_iterator{ Root() / "cache/envs" })
	{
		if (entry.path().extension() == ".json")
		{
			fs::remove(entry.path());
		}
	}
	fs::remove(request.lockfile); // the key is the first one again
	File((directory / "half-written").string(), "");
	File(directory.string() + ".unfinished", "");

	// When
	const auto again = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(again.has_value()) << again.error().message;
	EXPECT_EQ(anpcx::test::Toolchain(*again).parent_path(), directory);
	EXPECT_FALSE(fs::exists(directory / "half-written"));
	EXPECT_FALSE(fs::exists(directory.string() + ".unfinished"));
}

TEST_F(Conan, GivenAFailedInstallWhenItEndsThenNoDirectoryIsLeft)
{
	// Given
	SetEnvironment("FAKE_GARBAGE", "1");

	// When
	const auto failed = anpcx::InstallDependencies(Request());

	// Then
	EXPECT_FALSE(failed.has_value());
	EXPECT_TRUE(fs::is_empty(Root() / "cache/envs/generators"));
}

TEST_F(Conan, GivenNoDefaultProfileWhenInstalledThenConanDetectsOne)
{
	// Given
	const auto request = Request();
	fs::remove(Root() / "home/profiles/default");

	// When
	const auto installed = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(installed.has_value()) << installed.error().message;
	EXPECT_TRUE(anpcx::ReadFile(Calls()).value_or("").starts_with("profile detect\n"));
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Conan, GivenSettingsWhenInstalledThenConanGetsThemAndAChangeInstallsAgain)
{
	// Given
	auto request = Request();
	File("project/mine.profile", "[settings]\nos=Linux\n");
	fs::remove(Root() / "home/profiles/default"); // neither profile is the default one
	request.root = Root() / "project";
	request.settings = { { "profile-host", "mine.profile" },
		                 { "profile-build", "named" },
		                 { "build-policy", "never" },
		                 { "remotes", { "company", "conancenter" } },
		                 { "settings", { { "compiler", { { "cppstd", "17" } } } } },
		                 { "options", { { "demo/*:shared", true } } },
		                 { "conf", { { "tools.build:jobs", 4 } } },
		                 { "args", { "--build-require" } } };

	// When
	const auto first = anpcx::InstallDependencies(request);
	const auto again = anpcx::InstallDependencies(request);
	const auto calls = anpcx::ReadFile(Calls()).value_or("");
	File("project/mine.profile", "[settings]\nos=Macos\n");
	const auto edited = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(again.has_value() && edited.has_value());
	EXPECT_EQ(again->status, anpcx::EnvironmentStatus::Reused);
	EXPECT_EQ(edited->status, anpcx::EnvironmentStatus::Installed);
	for (const auto& argument : { "-pr:h=" + (Root() / "project/mine.profile").string(), std::string{ "-pr:b=named" },
	                              std::string{ "--build=never" }, std::string{ "-r=company -r=conancenter" },
	                              std::string{ "-o demo/*:shared=True" }, std::string{ "-c tools.build:jobs=4" },
	                              std::string{ "--build-require" } })
	{
		EXPECT_TRUE(calls.contains(argument)) << argument << "\n" << calls;
	}
	// The later one wins in Conan.
	EXPECT_LT(calls.find("compiler.cppstd=20"), calls.find("compiler.cppstd=17"));
}

TEST_F(Conan, GivenSettingsConanCannotTakeWhenInstalledThenRefuses)
{
	for (const auto* const text : { R"({"profile": "x"})", R"({"settings": {"build_type": "Debug"}})", R"({"profile-host": ["a", "b"]})",
	                                R"({"args": ["--lockfile=x"]})", R"({"args": ["--lockfile-o=x"]})", R"({"args": ["-r=x"]})",
	                                R"({"env": {"CONAN_HOME": "x"}})", R"({"conflict-attempts": 0})" })
	{
		// Given
		auto request = Request();
		request.settings = anpcx::ProviderSettings::parse(text);

		// When
		const auto installed = anpcx::InstallDependencies(request);

		// Then
		ASSERT_FALSE(installed.has_value()) << text;
		EXPECT_EQ(CallCount(), 0);
	}
}

TEST_F(Conan, GivenAnotherProvidersLockfileWhenUsedThenRefusesUnlessUpdating)
{
	// Given
	const auto request = Request();
	File("project/anpcx.lock", R"({"provider":"vcpkg"})");

	// When
	const auto installed = anpcx::InstallDependencies(request);
	const auto locked = anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Keep });
	const auto updated = anpcx::LockDependencies({ .prepare = request, .pins = anpcx::PinPolicy::Resolve });

	// Then
	ASSERT_FALSE(installed.has_value());
	EXPECT_TRUE(installed.error().message.contains("anpcx update"));
	EXPECT_FALSE(locked.has_value());
	EXPECT_TRUE(updated.has_value());
}

namespace
{
	// What Conan reports for fmt and spdlog asked for in that order.
	constexpr const char* FmtConflict{ R"({"graph":{"error":{"type":"conflict","name":"fmt",)"
		                               R"("branch1":{"src_ref":"None","require":{"require":"fmt/[*]"}},)"
		                               R"("branch2":{"src_ref":"spdlog/1.17.0","require":{"require":"fmt/12.1.0"}}}}})" };

	class ConanConflict : public Conan
	{
	protected:
		anpcx::PrepareRequest Declared(const std::string& fmt)
		{
			auto request = Request();
			request.source = anpcx::DeclaredRequirements{ .packages = { { "fmt", fmt }, { "spdlog", "*" } } };
			request.directory = Root() / "project/.anpcx";
			SetEnvironment("FAKE_CONFLICT", FmtConflict);
			return request;
		}
	};
}

TEST(Conflicts, GivenARangeWhenRelaxedThenItIsAskedForLastAndNotChanged)
{
	// Given
	anpcx::Relaxation relaxation{ .packages = { { "fmt", ">=11" }, { "spdlog", "*" } } };

	// When
	const auto change = anpcx::Relax(relaxation, anpcx::ParseConflict(FmtConflict).value_or(anpcx::Conflict{}));

	// Then
	ASSERT_TRUE(change.has_value());
	EXPECT_EQ(relaxation.packages.back().name, "fmt");
	EXPECT_EQ(relaxation.packages.back().version, ">=11");
}

TEST(Conflicts, GivenAnExactVersionWhenRelaxedThenOnlyTheAutomaticPackageIsHeldBack)
{
	// Given
	anpcx::Relaxation relaxation{ .packages = { { "fmt", "11.0.2" }, { "spdlog", "*" } } };
	const auto conflict = anpcx::ParseConflict(FmtConflict);

	// When
	const auto first = anpcx::Relax(relaxation, conflict.value_or(anpcx::Conflict{}));
	const auto again = anpcx::Relax(relaxation, conflict.value_or(anpcx::Conflict{}));

	// Then
	EXPECT_TRUE(first.has_value());
	EXPECT_FALSE(again.has_value()) << "the same answer twice ends the retries";
	EXPECT_EQ(relaxation.packages.front().version, "11.0.2");
	EXPECT_EQ(relaxation.packages.back().version, "<1.17.0");
}

TEST(Conflicts, GivenOnlyUserConstraintsWhenRelaxedThenNothingChanges)
{
	// Given
	anpcx::Relaxation relaxation{ .packages = { { "fmt", "11.0.2" }, { "spdlog", "1.17.0" } } };

	// When
	const auto change = anpcx::Relax(relaxation, anpcx::ParseConflict(FmtConflict).value_or(anpcx::Conflict{}));

	// Then
	EXPECT_FALSE(change.has_value());
}

TEST(Conflicts, GivenAnotherFailureWhenParsedThenThereIsNoConflict)
{
	// Given
	const auto* const missing = R"({"graph":{"error":{"type":"missing"}}})";

	// When
	const auto conflict = anpcx::ParseConflict(missing);

	// Then
	EXPECT_FALSE(conflict.has_value());
	EXPECT_FALSE(anpcx::ParseConflict("not json").has_value());
}

TEST_F(ConanConflict, GivenAnOrderThatClashesWhenInstalledThenAsksAgainAndLocks)
{
	// Given
	const auto request = Declared("*");
	SetEnvironment("FAKE_FIRST", "fmt");

	// When
	const auto environment = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(environment.has_value()) << environment.error().message;
	EXPECT_EQ(CallCount(), 3) << "install, graph info, install";
	EXPECT_TRUE(fs::exists(request.lockfile));
}

TEST_F(ConanConflict, GivenAnUnsatisfiableVersionWhenInstalledThenSuggestsOneAndKeepsTheLockfile)
{
	// Given
	const auto request = Declared("11.0.2");
	SetEnvironment("FAKE_FIRST", "[a-z]*");

	// When
	const auto environment = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(environment.has_value());
	EXPECT_NE(environment.error().message.find("ask for fmt@12.1.0"), std::string::npos) << environment.error().message;
	EXPECT_FALSE(fs::exists(request.lockfile));
}

TEST_F(ConanConflict, GivenNewestResolutionWhenOnlyAnOlderReleaseWouldFitThenDoesNotHoldItBack)
{
	// Given
	auto request = Declared("11.0.2");
	request.resolution = anpcx::ResolutionMode::Newest;
	SetEnvironment("FAKE_FIRST", "[a-z]*");

	// When
	const auto environment = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(environment.has_value());
	EXPECT_EQ(CallCount(), 2) << "install, graph info";
}

TEST_F(ConanConflict, GivenExactResolutionWhenAPackageHasNoVersionThenIsAUsageErrorBeforeConanRuns)
{
	// Given
	auto request = Declared("11.0.2");
	request.resolution = anpcx::ResolutionMode::Exact;

	// When
	const auto environment = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(environment.has_value());
	EXPECT_EQ(environment.error().kind, anpcx::ErrorKind::Usage);
	EXPECT_EQ(CallCount(), 0);
}

TEST(ConanGraph, GivenConanOutputWhenParsedThenOnlyDirectEdgesAreKept)
{
	// Given
	const auto* const output = R"({"graph":{"nodes":{
		"0":{"ref":"conanfile","dependencies":{"1":{"direct":true},"10":{"direct":false},"2":{"direct":true}}},
		"10":{"ref":"fmt/11.2.0#abc","name":"fmt","version":"11.2.0","context":"host"},
		"1":{"ref":"spdlog/1.15.3","name":"spdlog","version":"1.15.3","dependencies":{"10":{"direct":true}}},
		"2":{"ref":"ninja/1.13.2@user/channel","context":"build"}}}})";

	// When
	const auto graph = anpcx::ParseConanGraph(output);

	// Then
	ASSERT_TRUE(graph.has_value());
	ASSERT_EQ(graph->nodes.size(), 4);
	EXPECT_EQ(graph->nodes[0].dependencies, (std::vector<std::size_t>{ 1, 2 }));
	EXPECT_EQ(graph->nodes[1].dependencies, (std::vector<std::size_t>{ 3 }));
	EXPECT_EQ(graph->nodes[2].name, "ninja");
	EXPECT_EQ(graph->nodes[2].version, "1.13.2");
	EXPECT_TRUE(graph->nodes[2].isBuildTool);
	EXPECT_EQ(graph->nodes[3].version, "11.2.0");
}

TEST(ConanGraph, GivenUnexpectedOutputWhenParsedThenFails)
{
	// Given
	for (const auto* const output : { "nonsense", "{}", R"({"graph":{"nodes":{}}})", R"({"graph":{"nodes":{"x":{}}}})" })
	{
		// When
		const auto graph = anpcx::ParseConanGraph(output);

		// Then
		EXPECT_FALSE(graph.has_value()) << output;
	}
}

TEST_F(Conan, GivenNothingToDependOnWhenInstalledThenNoMakeFileIsExpected)
{
	// Given
	SetEnvironment("FAKE_EMPTY", "1");
	const auto request = Request("conanfile.txt", "[requires]\n");

	// When
	const auto first = anpcx::InstallDependencies(request);
	const auto second = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value()) << second.error().message;
	EXPECT_TRUE(first->targets.empty());
	EXPECT_EQ(second->status, anpcx::EnvironmentStatus::Reused);
}

TEST(Compatibility, GivenAProfilesCompilerWhenComparedThenOnlyAnotherFamilyIsAMismatch)
{
	// Given
	const std::string apple{ "#define __apple_build_version__ 1\n#define __clang__ 1\n#define __clang_major__ 17\n" };
	const std::string gcc{ "#define __GNUC__ 14\n" };
	const std::string msvc{ "#define _MSC_VER 1944\n" };

	// When
	const auto same = anpcx::CompilerDifference(apple, "apple-clang", "17.0");
	const auto older = anpcx::CompilerDifference(apple, "apple-clang", "16");
	const auto llvm = anpcx::CompilerDifference(apple, "clang", "17");
	const auto gnu = anpcx::CompilerDifference(gcc, "clang", "18");
	const auto toolset = anpcx::CompilerDifference(msvc, "msvc", "193");

	// Then
	EXPECT_TRUE(same.mismatch.empty() && same.note.empty());
	EXPECT_TRUE(older.mismatch.empty() && !older.note.empty());
	EXPECT_FALSE(llvm.mismatch.empty());
	EXPECT_FALSE(gnu.mismatch.empty());
	EXPECT_TRUE(toolset.mismatch.empty() && !toolset.note.empty());
	EXPECT_TRUE(anpcx::CompilerDifference(msvc, "clang", "18").mismatch.empty());
	EXPECT_FALSE(anpcx::CompilerDifference(msvc + "#define _M_X64 1\n", "clang", "18", "armv8").mismatch.empty());
}

TEST_F(Conan, GivenADefaultProfileOfAnotherCompilerWhenInstalledThenRefusesUnlessTheProfileIsNamed)
{
	// Given
	Tool("other-cxx", "echo '#define __GNUC__ 14'\n");
	SetEnvironment("CXX", (Root() / "tools/other-cxx").string());
	SetEnvironment("FAKE_PROFILE", R"({"host":{"settings":{"compiler":"apple-clang","compiler.version":"17"}}})");
	auto request = Request();

	// When
	const auto refused = anpcx::InstallDependencies(request);
	const auto calls = CallCount();
	request.settings = { { "profile-host", "default" } };
	const auto chosen = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(refused.has_value());
	EXPECT_TRUE(refused.error().message.contains("apple-clang")) << refused.error().message;
	EXPECT_EQ(calls, 0);
	EXPECT_TRUE(chosen.has_value()) << chosen.error().message;
}

TEST_F(Conan, GivenAProfileThatIncludesAnotherWhenTheIncludedOneChangesThenConanRunsAgain)
{
	// Given
	File("home/profiles/base", "[settings]\nos=Linux\n");
	File("home/profiles/default", "include(base)\n");
	const auto request = Request();
	const auto first = anpcx::InstallDependencies(request);
	const auto again = anpcx::InstallDependencies(request);
	const auto reused = CallCount();

	// When
	File("home/profiles/base", "[settings]\nos=Macos\n");
	const auto edited = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(first.has_value() && again.has_value() && edited.has_value());
	EXPECT_EQ(reused, 1);
	EXPECT_EQ(CallCount(), 2);
}

TEST_F(Conan, GivenATemplatedProfileWhenItsInputsAreDeclaredThenTheyDecideReuse)
{
	// Given
	File("home/profiles/default", "[settings]\nos={{ os.getenv('WANTED_OS') }}\n");
	SetEnvironment("WANTED_OS", "Linux");
	auto request = Request();
	request.settings = { { "profile-inputs", { "env:WANTED_OS" } } };
	const auto first = anpcx::InstallDependencies(request);
	const auto again = anpcx::InstallDependencies(request);
	const auto reused = CallCount();

	// When
	SetEnvironment("WANTED_OS", "Macos");
	const auto changed = anpcx::InstallDependencies(request);

	// Then
	ASSERT_TRUE(first.has_value() && again.has_value() && changed.has_value());
	EXPECT_EQ(reused, 1);
	EXPECT_EQ(CallCount(), 2);
}

TEST_F(ConanConflict, GivenConflictsThatBringBackAnEarlierRequestWhenInstalledThenStopsAsking)
{
	// Given
	const auto request = Declared("1.0"); // exact, so it stays first and Conan keeps refusing
	const auto clash = [](const std::string& by) {
		return R"({"graph":{"error":{"type":"conflict","name":"fmt","branch1":{"src_ref":"None","require":{"require":"fmt/1.0"}},)"
		       R"("branch2":{"src_ref":")" +
		    by + R"(","require":{"require":"fmt/2.0"}}}}})";
	};
	SetEnvironment("FAKE_CONFLICT", clash("spdlog/2.0"));
	SetEnvironment("FAKE_OTHER_CONFLICT", clash("spdlog/1.0"));
	SetEnvironment("FAKE_FIRST", "fmt");

	// When
	const auto environment = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(environment.has_value());
	EXPECT_TRUE(environment.error().message.contains("no versions satisfy")) << environment.error().message;
}

TEST_F(ConanConflict, GivenABudgetOfOneAttemptWhenItClashesThenSaysTheBudgetRanOut)
{
	// Given
	auto request = Declared("*");
	request.settings = { { "conflict-attempts", 1 } };
	SetEnvironment("FAKE_FIRST", "fmt");

	// When
	const auto environment = anpcx::InstallDependencies(request);

	// Then
	ASSERT_FALSE(environment.has_value());
	EXPECT_TRUE(environment.error().message.contains("conflict-attempts")) << environment.error().message;
}

TEST(Compatibility, GivenTheSameCompilerWhenTheTargetOrStandardLibraryDiffersThenRefuses)
{
	const std::string gcc{ "#define __GNUC__ 14\n#define __linux__ 1\n#define __aarch64__ 1\n"
		                   "#define __GLIBCXX__ 20240101\n#define _GLIBCXX_USE_CXX11_ABI 1\n" };
	EXPECT_TRUE(anpcx::CompilerDifference(gcc, "gcc", "14", "armv8", "libstdc++11", "Linux").mismatch.empty());
	EXPECT_FALSE(anpcx::CompilerDifference(gcc, "gcc", "14", "x86_64").mismatch.empty());
	EXPECT_FALSE(anpcx::CompilerDifference(gcc, "gcc", "14", "armv8", "libstdc++").mismatch.empty());
	EXPECT_FALSE(anpcx::CompilerDifference(gcc, "gcc", "14", "armv8", "libc++").mismatch.empty());
	EXPECT_FALSE(anpcx::CompilerDifference(gcc, "gcc", "14", "armv8", "", "Windows").mismatch.empty());
}

TEST_F(Conan, GivenAPackageLibraryWithRestoredMtimeWhenReusedThenReportsTampering)
{
	const auto library = File("package/lib/demo.a", "old");
	const auto time = fs::last_write_time(library);
	const auto request = Request();
	ASSERT_TRUE(anpcx::InstallDependencies(request).has_value());
	File("package/lib/demo.a", "new");
	fs::last_write_time(library, time);

	const auto result = anpcx::InstallDependencies(request);

	ASSERT_FALSE(result.has_value());
	EXPECT_TRUE(result.error().message.contains("demo.a"));
}
