// NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange): any job count is a value of Jobs
#include <TestSupport.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <application/BuildService.h>

#include <build/systems/cmake/Build.h>

namespace
{
	namespace fs = std::filesystem;

	class Build : public anpcx::test::SandboxTest
	{
	protected:
		anpcx::Result<anpcx::BuildResult> Run(const anpcx::BuildOptions& options = { .toolOutput = anpcx::OutputRouting::Stderr })
		{
			const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());
			EXPECT_TRUE(project.has_value());
			return anpcx::Build(anpcx::DefaultComponents(), *project, options);
		}
	};
}

TEST_F(Build, GivenABuiltProjectWhenBuiltAgainThenConfigureIsSkipped)
{
	// Given
	CMakeApp();
	const auto first = Run();

	// When
	const auto second = Run();

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value()) << second.error().message;
	EXPECT_EQ(first->configure, anpcx::ConfigureStatus::Performed);
	EXPECT_EQ(second->configure, anpcx::ConfigureStatus::Skipped);
	for (const auto& step : second->steps.value_or(std::vector<anpcx::Step>{}))
	{
		ADD_FAILURE() << "built again: " << step.output;
	}
	EXPECT_TRUE(second->steps.has_value());
}

TEST_F(Build, GivenChangedCompilerFlagsWhenBuiltThenReconfigures)
{
	// Given
	CMakeApp();
	ASSERT_TRUE(Run().has_value());

	// When
	SetEnvironment("CXXFLAGS", "-DCHANGED");
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value());
	EXPECT_EQ(report->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Build, GivenMakeAndAPlainPathWhenBuiltThenWorksWithoutNinjaOrACache)
{
	// Given
	CMakeApp();
	SetEnvironment("CMAKE_GENERATOR", "Unix Makefiles");

	// When
	const auto report =
	    Run({ .policies = { .compilerCache = anpcx::CachePolicy::Disabled }, .target = "app", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_FALSE(report->steps.has_value());
	EXPECT_EQ(report->compilerCache, "");
}

TEST_F(Build, GivenJobsDefinitionsAndATargetWhenBuiltThenPassesThemOn)
{
	// Given
	CMakeApp();

	// When
	const auto report =
	    Run({ .configuration = { .buildType = anpcx::BuildType::Release, .jobs = anpcx::Jobs{ 2 } },
	          .target = "app",
	          .definitions = { "MARK=1" },
	          .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->buildDirectory.filename(), "Release");
	EXPECT_TRUE(anpcx::ReadFile(report->buildDirectory / "CMakeCache.txt").value_or("").contains("MARK:"));
}

TEST_F(Build, GivenAParallelLevelWhenBuiltThenGoesThroughCMake)
{
	// Given
	CMakeApp();
	SetEnvironment("CMAKE_BUILD_PARALLEL_LEVEL", "2");

	// When
	const auto report =
	    Run({ .configuration = { .jobs = anpcx::Jobs{ 1 } }, .target = "app", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	EXPECT_TRUE(report.has_value());
}

TEST_F(Build, GivenOnlySccacheWhenBuiltThenUsesIt)
{
	// Given
	CMakeApp();
	Tool("sccache", "exec \"$@\"\n");
	Hide({ "ccache" });

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->compilerCache, "sccache");
	EXPECT_FALSE(report->statistics.has_value());
}

TEST_F(Build, GivenCcacheWhenBuiltThenReportsThisBuildOnly)
{
	// Given
	if (!anpcx::Which("ccache"))
	{
		GTEST_SKIP() << "ccache is not installed";
	}
	if (anpcx::GetEnvironment("CXX") == "clang-cl")
	{
		GTEST_SKIP() << "CMake passes clang-cl -clang:-MF, which ccache refuses since 4.14.1";
	}
	CMakeApp();

	// When
	// With cl, CMake's Debug default passes /Zi, which ccache does not cache.
	const auto report =
	    Run({ .configuration = { .buildType = anpcx::BuildType::Release }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value());
	ASSERT_TRUE(report->statistics.has_value());
	const auto statistics = report->statistics.value_or(anpcx::CacheStatistics{});
	EXPECT_EQ(statistics.hits + statistics.misses, 1)
	    << anpcx::ReadFile(report->buildDirectory / "anpcx-ccache-stats.log").value_or("no log");
}

TEST_F(Build, GivenACacheThatLogsNothingWhenBuiltThenReportsNoStatistics)
{
	// Given
	CMakeApp();
	Tool("ccache", "exec \"$@\"\n");

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_FALSE(report->statistics.has_value());
}

TEST_F(Build, GivenAStatisticsLogWhenBuiltThenCountsHitsAndMisses)
{
	// Given
	CMakeApp();
	Tool("ccache", "printf '# a\\ndirect_cache_hit\\npreprocessed_cache_hit\\ncache_miss\\nlocal_storage_miss\\n' >> \"$CCACHE_STATSLOG\"\nexec \"$@\"\n");

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	const auto statistics = report->statistics.value_or(anpcx::CacheStatistics{});
	EXPECT_GT(statistics.hits, 0);
	EXPECT_EQ(statistics.hits, 2 * statistics.misses);
}

TEST_F(Build, GivenAUserBuildDirectoryWhenBuiltThenItIsNotReconfiguredUnlessAsked)
{
	// Given
	CMakeApp();
	const auto mine = Root() / "mine";
	std::string output;
	ASSERT_EQ(anpcx::Run({ .arguments = { "cmake", "-S", ".", "-B", mine.string(), "-DKEEP=1" }, .capture = &output }), 0);

	// When
	const auto plain = Run({ .buildDirectory = mine, .toolOutput = anpcx::OutputRouting::Stderr });
	const auto asked = Run({ .buildDirectory = mine, .definitions = { "MORE=1" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(plain.has_value());
	ASSERT_TRUE(asked.has_value());
	EXPECT_EQ(plain->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(asked->configure, anpcx::ConfigureStatus::Performed);
	EXPECT_TRUE(anpcx::ReadFile(mine / "CMakeCache.txt").value_or("").contains("KEEP:"));
}

TEST_F(Build, GivenAPresetWithIncludesWhenAnIncludedFileChangesThenConfiguresAgain)
{
	// Given
	CMakeApp();
	File("more.json", R"({"version":4})");
	File("CMakePresets.json", R"({"version":4,"include":["more.json"],"configurePresets":[{"name":"p","generator":"Ninja","binaryDir":"${sourceDir}/out"}]})");
	const anpcx::BuildOptions options{ .preset = "p", .toolOutput = anpcx::OutputRouting::Stderr };
	const auto first = Run(options);

	// When
	const auto second = Run(options);
	File("more.json", R"({"version":4,"configurePresets":[]})");
	const auto third = Run(options);

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value());
	ASSERT_TRUE(third.has_value());
	EXPECT_EQ(second->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(third->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Build, GivenAConanfileWhenBuiltThenUsesItsToolchain)
{
	// Given
	CMakeApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n");
	File("home/profiles/default", "");
	SetEnvironment("CONAN_HOME", (Root() / "home").string());
	Tool(
	    "conan",
	    "for a in \"$@\"; do case $a in --output-folder=*) o=${a#*=};; esac; done\nmkdir -p $(printf '%s' \"$o\" | "
	    "sed 's/ /\\\\ /g') 2>/dev/null; mkdir -p \"$o\"; echo 'set(FROM_CONAN 1)' > \"$o/conan_toolchain.cmake\"; "
	    ": > \"$o/conandeps.mk\"\necho '{\"graph\":{\"nodes\":{\"0\":{\"dependencies\":{}}}}}'\n");

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->dependencies, anpcx::EnvironmentStatus::Installed);
}

TEST_F(Build, GivenBrokenSourcesWhenBuiltThenFailsAsABuildFailure)
{
	// Given
	CMakeApp();
	File("main.cpp", "int main( {");

	// When
	const auto report = Run();

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_EQ(report.error().kind, anpcx::ErrorKind::Failed);
}

TEST_F(Build, GivenABrokenCMakeFileWhenBuiltThenConfigureFails)
{
	// Given
	File("CMakeLists.txt", "this is not cmake(");

	// When
	const auto report = Run();

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_TRUE(report.error().message.contains("configure"));
}

TEST_F(Build, GivenNoCMakeOrABadPresetWhenBuiltThenFails)
{
	// Given
	CMakeApp();

	// When
	const auto badPreset = Run({ .preset = "../x" });
	SetEnvironment("PATH", Root().string());
	const auto noCMake = Run();

	// Then
	EXPECT_FALSE(badPreset.has_value());
	EXPECT_FALSE(noCMake.has_value());
}

TEST_F(Build, GivenAFileWhereTheBuildDirectoryBelongsWhenBuiltThenFails)
{
	// Given
	CMakeApp();
	File("blocked", "");

	// When
	const auto report = Run({ .buildDirectory = Root() / "blocked/inside" });

	// Then
	EXPECT_FALSE(report.has_value());
}

TEST_F(Build, GivenACacheValueThatNamesAnotherEntryWhenBuiltThenReadsTheRightOne)
{
	// Given
	CMakeApp();

	// When
	const auto report = Run({ .definitions = { "AAA=CMAKE_GENERATOR" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_TRUE(report->steps.has_value());
}

TEST_F(Build, GivenTheManifestTurnsTheCacheOffWhenBuiltThenNoLauncherIsUsed)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\n[build]\ncache = false\n");
	File("src/main.cpp", "int main() {}\n");

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->compilerCache, "");
}

TEST_F(Build, GivenTheUsersOwnLauncherWhenBuiltThenItIsNotReplaced)
{
	// Given
	CMakeApp();
	const auto wrapper = Tool("wrapper", "exec \"$@\"\n");
	SetEnvironment("CMAKE_CXX_COMPILER_LAUNCHER", wrapper.string());

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_TRUE(report->compilerCache.contains("wrapper")) << report->compilerCache;
}

TEST_F(Build, GivenADeletedMakefileWhenBuiltAgainThenReconfigures)
{
	// Given
	CMakeApp();
	SetEnvironment("CMAKE_GENERATOR", "Unix Makefiles");
	const auto first = Run();
	ASSERT_TRUE(first.has_value()) << first.error().message;
	const auto unchanged = Run();

	// When
	fs::remove(first->buildDirectory / "Makefile");
	const auto repaired = Run();

	// Then
	ASSERT_TRUE(unchanged.has_value() && repaired.has_value());
	EXPECT_EQ(unchanged->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(repaired->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Build, GivenAUserBuildDirectoryWhenAPresetIsNamedThenItIsConfigured)
{
	// Given
	CMakeApp();
	File("CMakePresets.json", R"({"version":3,"configurePresets":[{"name":"p","generator":"Ninja"}]})");
	const auto mine = Root() / "mine";
	ASSERT_TRUE(Run({ .preset = "p", .buildDirectory = mine, .toolOutput = anpcx::OutputRouting::Stderr }).has_value());

	// When
	const auto again = Run({ .preset = "p", .buildDirectory = mine, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(again.has_value()) << again.error().message;
	EXPECT_EQ(again->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Build, GivenNoCompilerCacheInstalledWhenBuiltThenNoLauncherIsUsed)
{
	// Given
	CMakeApp();
	Hide({ "ccache", "sccache" });

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->compilerCache, "");
}

TEST_F(Build, GivenAnUnusableProjectLockWhenBuiltThenFails)
{
	// Given
	CMakeApp();
	std::filesystem::create_directories(Root() / ".anpcx/lock"); // a directory cannot be opened for locking
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());

	// When
	const auto report = anpcx::Build(anpcx::DefaultComponents(), *project, {});

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_TRUE(report.error().message.contains("cannot lock"));
}

TEST_F(Build, GivenAUserToolchainWhenDependenciesAlsoNeedOneThenConanIsAskedToIncludeIt)
{
	// Given
	CMakeApp();
	File("mine.cmake", "set(FROM_USER 1)\n");
	File("conanfile.txt", "[requires]\ndemo/1.0\n");
	File("home/profiles/default", "");
	SetEnvironment("CONAN_HOME", (Root() / "home").string());
	const auto calls = Root() / "calls";
	Tool(
	    "conan",
	    "echo \"$@\" >> '" + calls.string() +
	        "'; for a in \"$@\"; do case $a in --output-folder=*) o=${a#*=};; esac; done\nmkdir -p \"$o\"; "
	        ": > \"$o/conan_toolchain.cmake\"; : > \"$o/conandeps.mk\"\necho "
	        "'{\"graph\":{\"nodes\":{\"0\":{\"dependencies\":{}}}}}'\n");

	// When
	const auto report = Run({ .definitions = { "CMAKE_TOOLCHAIN_FILE=mine.cmake" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_TRUE(
	    anpcx::ReadFile(calls).value_or("").contains(
	        "&:tools.cmake.cmaketoolchain:user_toolchain=[\"" + (Root() / "mine.cmake").string() + "\"]"));
}

TEST_F(Build, GivenAPresetWithItsOwnToolchainWhenDependenciesNeedOneThenReportsTheConflict)
{
	// Given
	CMakeApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n");
	File("CMakePresets.json", R"({"version":6,"configurePresets":[{"name":"own","toolchainFile":"mine.cmake"}]})");

	// When
	const auto report = Run({ .preset = "own", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_TRUE(report.error().message.contains("toolchain"));
}

TEST_F(Build, GivenAPresetWithoutAToolchainWhenDependenciesNeedOneThenBuilds)
{
	// Given
	CMakeApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n");
	File("CMakePresets.json", R"({"version":6,"configurePresets":[{"name":"own","generator":"Ninja"}]})");
	File("home/profiles/default", "");
	SetEnvironment("CONAN_HOME", (Root() / "home").string());
	Tool(
	    "conan",
	    "for a in \"$@\"; do case $a in --output-folder=*) o=${a#*=};; esac; done\nmkdir -p \"$o\"; "
	    ": > \"$o/conan_toolchain.cmake\"; : > \"$o/conandeps.mk\"\necho "
	    "'{\"graph\":{\"nodes\":{\"0\":{\"dependencies\":{}}}}}'\n");

	// When
	const auto report = Run({ .preset = "own", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}

TEST_F(Build, GivenASingleConfigProjectThatCachesConfigurationTypesWhenBuiltThenStaysSingleConfig)
{
	// Given
	CMakeApp("x", "set(CMAKE_CONFIGURATION_TYPES \"Debug;Release\" CACHE STRING \"\")\n");

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->configuration, "");
}

TEST_F(Build, GivenAChosenGeneratorWhenBuiltThenCMakeUsesItAndAUsersDirectoryKeepsItsOwn)
{
	// Given
	CMakeApp();
	const anpcx::BuildOptions mine{ .components = { .generator = "Ninja" },
		                            .buildDirectory = Root() / "mine",
		                            .toolOutput = anpcx::OutputRouting::Stderr };
	ASSERT_TRUE(Run(mine).has_value());

	// When
	const auto make = Run({ .components = { .generator = "Unix Makefiles" }, .toolOutput = anpcx::OutputRouting::Stderr });
	auto other = mine;
	other.components.generator = "Unix Makefiles";
	const auto conflict = Run(other);

	// Then
	ASSERT_TRUE(make.has_value()) << make.error().message;
	EXPECT_FALSE(make->steps.has_value());
	ASSERT_FALSE(conflict.has_value());
	EXPECT_TRUE(conflict.error().message.contains("Ninja"));
}

TEST_F(Build, GivenAPresetWhenAnUnrelatedOneSetsAToolchainThenItDoesNotMatter)
{
	// Given
	CMakeApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n");
	File(
	    "CMakePresets.json",
	    R"({"version":6,"configurePresets":[{"name":"base","generator":"Ninja"},{"name":"own","inherits":"base"},)"
	    R"({"name":"other","toolchainFile":"mine.cmake"}]})");
	File("home/profiles/default", "");
	SetEnvironment("CONAN_HOME", (Root() / "home").string());
	Tool(
	    "conan",
	    "for a in \"$@\"; do case $a in --output-folder=*) o=${a#*=};; esac; done\nmkdir -p \"$o\"; "
	    ": > \"$o/conan_toolchain.cmake\"; : > \"$o/conandeps.mk\"\necho "
	    "'{\"graph\":{\"nodes\":{\"0\":{\"dependencies\":{}}}}}'\n");

	// When
	const auto report = Run({ .preset = "own", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}

TEST_F(Build, GivenADirectoryAnpcxConfiguredWhenTheInputsChangeThenItIsConfiguredAgain)
{
	// Given
	CMakeApp();
	const auto options = anpcx::BuildOptions{ .buildDirectory = Root() / "mine", .toolOutput = anpcx::OutputRouting::Stderr };
	const auto first = Run(options);
	const auto unchanged = Run(options);

	// When
	SetEnvironment("CXXFLAGS", "-DCHANGED");
	const auto changed = Run(options);

	// Then
	ASSERT_TRUE(first.has_value() && unchanged.has_value() && changed.has_value());
	EXPECT_EQ(unchanged->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(changed->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Build, GivenADirectoryTheUserConfiguredWhenATypeIsAskedForThenItIsApplied)
{
	// Given
	CMakeApp();
	const auto mine = Root() / "mine";
	std::string output;
	ASSERT_EQ(anpcx::Run({ .arguments = { "cmake", "-G", "Ninja", "-S", ".", "-B", mine.string(), "-DCMAKE_BUILD_TYPE=Release" }, .capture = &output }), 0);
	const anpcx::BuildOptions debug{ .configuration = { .buildType = anpcx::BuildType::Debug },
		                             .buildDirectory = mine,
		                             .toolOutput = anpcx::OutputRouting::Stderr };

	// When
	const auto plain = Run({ .buildDirectory = mine, .toolOutput = anpcx::OutputRouting::Stderr });
	const auto changed = Run(debug);
	const auto again = Run(debug);

	// Then
	ASSERT_TRUE(plain.has_value() && changed.has_value() && again.has_value());
	EXPECT_EQ(plain->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(changed->configure, anpcx::ConfigureStatus::Performed);
	EXPECT_TRUE(anpcx::ReadFile(mine / "CMakeCache.txt").value_or("").contains("CMAKE_BUILD_TYPE:STRING=Debug"));
	EXPECT_EQ(again->configure, anpcx::ConfigureStatus::Skipped);
}

namespace
{
	// A CMake that only writes what one of its generators would leave behind.
	class ForeignGenerator : public Build, public ::testing::WithParamInterface<std::pair<const char*, const char*>>
	{};
}

TEST_P(ForeignGenerator, GivenAGeneratorWithItsOwnProjectFileWhenBuiltAgainThenConfigureIsSkipped)
{
	// Given
	const auto [generator, file] = GetParam();
	CMakeApp();
	Tool(
	    "cmake",
	    std::string{ "[ \"$1\" = --build ] && exit 0\n"
	                 "while [ $# -gt 0 ]; do [ \"$1\" = -B ] && out=$2; shift; done\n"
	                 "printf 'CMAKE_GENERATOR:INTERNAL=" } +
	        generator + "\\nCMAKE_PROJECT_NAME:STATIC=app\\n' > \"$out/CMakeCache.txt\"\n: > \"$out/" + file + "\"\n");
	const anpcx::BuildOptions options{ .components = { .generator = generator }, .toolOutput = anpcx::OutputRouting::Stderr };
	const auto first = Run(options);
	ASSERT_TRUE(first.has_value()) << first.error().message;

	// When
	const auto unchanged = Run(options);
	fs::remove(first->buildDirectory / file);
	const auto repaired = Run(options);

	// Then
	ASSERT_TRUE(unchanged.has_value() && repaired.has_value());
	EXPECT_EQ(unchanged->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(repaired->configure, anpcx::ConfigureStatus::Performed);
}

INSTANTIATE_TEST_SUITE_P(
    All,
    ForeignGenerator,
    ::testing::Values(std::pair{ "Xcode", "app.xcodeproj" }, std::pair{ "Visual Studio 17 2022", "app.sln" }, std::pair{ "Visual Studio 18 2026", "app.slnx" }));
// NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)

TEST_F(Build, GivenAPresetWithAReadableToolchainWhenDependenciesNeedOneThenConanIncludesIt)
{
	// Given
	CMakeApp("x", "if(NOT FROM_PRESET)\nmessage(FATAL_ERROR \"lost\")\nendif()\n");
	File("conanfile.txt", "[requires]\ndemo/1.0\n");
	File("mine.cmake", "set(FROM_PRESET 1)\n");
	File("CMakePresets.json", R"({"version":6,"configurePresets":[{"name":"own","generator":"Ninja","toolchainFile":"mine.cmake"}]})");
	File("home/profiles/default", "");
	SetEnvironment("CONAN_HOME", (Root() / "home").string());
	// Conan's toolchain includes the user's one, as `user_toolchain` makes it.
	Tool(
	    "conan",
	    "for a in \"$@\"; do case $a in --output-folder=*) o=${a#*=};; *user_toolchain=*) u=${a#*=[\\\"}; "
	    "u=${u%\\\"]};; esac; done\n"
	    "[ -n \"$o\" ] && mkdir -p \"$o\" && echo \"include(\\\"$u\\\")\" > \"$o/conan_toolchain.cmake\" && : > "
	    "\"$o/conandeps.mk\"\n"
	    "echo '{\"graph\":{\"nodes\":{\"0\":{\"dependencies\":{}}}}}'\n");

	// When
	const auto report = Run({ .preset = "own", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}
