#include <TestSupport.h>

#include <build/backends/cmake/Build.h>

namespace
{
	namespace fs = std::filesystem;

	class Build : public anpcx::test::SandboxTest
	{
	protected:
		anpcx::Result<anpcx::Report> Run(const anpcx::BuildOptions& options = { .isLoggingToStderr = true })
		{
			const auto project = anpcx::FindProject(Root());
			EXPECT_TRUE(project.has_value());
			return anpcx::Build(*project, options);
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
	EXPECT_TRUE(first->isConfigured);
	EXPECT_FALSE(second->isConfigured);
	EXPECT_EQ(second->steps.value_or(std::vector<anpcx::Step>{ {} }).size(), 0U);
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
	EXPECT_TRUE(report->isConfigured);
}

TEST_F(Build, GivenMakeAndAPlainPathWhenBuiltThenWorksWithoutNinjaOrACache)
{
	// Given
	CMakeApp();
	SetEnvironment("CMAKE_GENERATOR", "Unix Makefiles");

	// When
	const auto report = Run({ .target = "app", .isCacheAllowed = false, .isLoggingToStderr = true });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_FALSE(report->isNinja);
	EXPECT_FALSE(report->steps.has_value());
	EXPECT_EQ(report->compilerCache, "");
}

TEST_F(Build, GivenJobsDefinitionsAndATargetWhenBuiltThenPassesThemOn)
{
	// Given
	CMakeApp();

	// When
	const auto report =
	    Run({ .config = "Release", .target = "app", .definitions = { "MARK=1" }, .jobs = 2, .isLoggingToStderr = true });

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
	const auto report = Run({ .target = "app", .jobs = 1, .isLoggingToStderr = true });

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
	CMakeApp();

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value());
	ASSERT_TRUE(report->statistics.has_value());
	const auto statistics = report->statistics.value_or(anpcx::CacheStatistics{});
	EXPECT_EQ(statistics.hits + statistics.misses, 1);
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
	const auto plain = Run({ .buildDirectory = mine, .isLoggingToStderr = true });
	const auto asked = Run({ .buildDirectory = mine, .definitions = { "MORE=1" }, .isLoggingToStderr = true });

	// Then
	ASSERT_TRUE(plain.has_value());
	ASSERT_TRUE(asked.has_value());
	EXPECT_FALSE(plain->isConfigured);
	EXPECT_TRUE(asked->isConfigured);
	EXPECT_TRUE(anpcx::ReadFile(mine / "CMakeCache.txt").value_or("").contains("KEEP:"));
}

TEST_F(Build, GivenAPresetWithIncludesWhenBuiltThenAlwaysConfigures)
{
	// Given
	CMakeApp();
	File("more.json", R"({"version":4})");
	File("CMakePresets.json", R"({"version":4,"include":["more.json"],"configurePresets":[{"name":"p","generator":"Ninja"}]})");
	const anpcx::BuildOptions options{ .preset = "p", .isLoggingToStderr = true };
	const auto first = Run(options);

	// When
	const auto second = Run(options);

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value());
	EXPECT_TRUE(second->isConfigured);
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
	EXPECT_TRUE(report->hasInstalledDependencies);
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
	const auto report = Run({ .definitions = { "AAA=CMAKE_GENERATOR" }, .isLoggingToStderr = true });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_TRUE(report->isNinja);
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
	EXPECT_FALSE(unchanged->isConfigured);
	EXPECT_TRUE(repaired->isConfigured);
}

TEST_F(Build, GivenAUserBuildDirectoryWhenAPresetIsNamedThenItIsConfigured)
{
	// Given
	CMakeApp();
	File("CMakePresets.json", R"({"version":3,"configurePresets":[{"name":"p","generator":"Ninja"}]})");
	const auto mine = Root() / "mine";
	ASSERT_TRUE(Run({ .preset = "p", .buildDirectory = mine, .isLoggingToStderr = true }).has_value());

	// When
	const auto again = Run({ .preset = "p", .buildDirectory = mine, .isLoggingToStderr = true });

	// Then
	ASSERT_TRUE(again.has_value()) << again.error().message;
	EXPECT_TRUE(again->isConfigured);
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
	const auto project = anpcx::FindProject(Root());

	// When
	const auto report = anpcx::Build(*project, {});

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
	const auto report = Run({ .definitions = { "CMAKE_TOOLCHAIN_FILE=mine.cmake" }, .isLoggingToStderr = true });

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
	const auto report = Run({ .preset = "own", .isLoggingToStderr = true });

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
	const auto report = Run({ .preset = "own", .isLoggingToStderr = true });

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
	const anpcx::BuildOptions mine{ .generator = "Ninja", .buildDirectory = Root() / "mine", .isLoggingToStderr = true };
	ASSERT_TRUE(Run(mine).has_value());

	// When
	const auto make = Run({ .generator = "Unix Makefiles", .isLoggingToStderr = true });
	auto other = mine;
	other.generator = "Unix Makefiles";
	const auto conflict = Run(other);

	// Then
	ASSERT_TRUE(make.has_value()) << make.error().message;
	EXPECT_FALSE(make->isNinja);
	ASSERT_FALSE(conflict.has_value());
	EXPECT_TRUE(conflict.error().message.contains("Ninja"));
}
