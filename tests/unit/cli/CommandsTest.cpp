#include <cli/Commands.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>

#include <TestSupport.h>

namespace
{
	namespace fs = std::filesystem;

	struct Outcome
	{
		anpcx::Result<int> result;
		std::string output;
	};

	class Commands : public anpcx::test::ConanSandboxTest
	{
	protected:
		static Outcome Execute(const std::vector<std::string>& arguments)
		{
			auto options = anpcx::ParseOptions(arguments);
			EXPECT_TRUE(options.has_value());
			testing::internal::CaptureStdout();
			testing::internal::CaptureStderr();
			auto result = anpcx::RunCommand(*options);
			std::fflush(stdout);
			auto output = testing::internal::GetCapturedStdout() + testing::internal::GetCapturedStderr();
			return { .result = std::move(result), .output = std::move(output) };
		}

		static std::string Succeeds(const std::vector<std::string>& arguments)
		{
			const auto outcome = Execute(arguments);
			EXPECT_TRUE(outcome.result.has_value())
			    << arguments.front() << ": " << (outcome.result ? "" : outcome.result.error().message);
			EXPECT_EQ(outcome.result.value_or(-1), 0) << arguments.front() << outcome.output;
			return outcome.output;
		}

		static void Fails(const std::vector<std::string>& arguments, const anpcx::ErrorKind kind)
		{
			const auto outcome = Execute(arguments);
			ASSERT_FALSE(outcome.result.has_value()) << arguments.front();
			EXPECT_EQ(outcome.result.error().kind, kind) << outcome.result.error().message;
		}
	};
}

TEST_F(Commands, GivenNoProjectWhenAskingForInformationThenItIsPrinted)
{
	// Given
	File("note", "");

	// When
	const auto help = Succeeds({ "help" });
	const auto version = Succeeds({ "version" });
	const auto environment = Succeeds({ "env" });
	const auto inspected = Succeeds({ "inspect" });
	const auto json = Succeeds({ "inspect", "--json" });

	// Then
	EXPECT_TRUE(help.contains("usage: anpcx"));
	EXPECT_TRUE(help.contains("<name> is one of: conan vcpkg pkg-config nix spack xrepo pixi conda cmake meson")) << help;
	EXPECT_TRUE(Succeeds({ "--help" }).contains("usage: anpcx"));
	EXPECT_TRUE(version.starts_with("anpcx "));
	EXPECT_TRUE(environment.contains("ANPCX_CACHE_DIR="));
	EXPECT_TRUE(inspected.contains("kind: unknown"));
	EXPECT_TRUE(json.contains("\"kind\""));
}

TEST_F(Commands, GivenToolsPresentOrAbsentWhenRunningDoctorThenTheExitCodeSaysWhich)
{
	// Given
	SetEnvironment("CXX", std::nullopt);

	// When
	const auto text = Succeeds({ "doctor" });
	const auto json = Succeeds({ "doctor", "--json" });
	SetEnvironment("PATH", Root().string());
	const auto bare = Execute({ "doctor" });

	// Then
	EXPECT_TRUE(text.contains("cmake"));
	EXPECT_TRUE(json.contains("\"cmake\""));
	EXPECT_EQ(bare.result, 3);
	EXPECT_TRUE(bare.output.contains("not found"));
}

TEST_F(Commands, GivenAnEmptyDirectoryWhenInitializedThenCreatesAProjectOnce)
{
	// Given
	fs::create_directories(Root() / "here");

	// When
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "here");
	Succeeds({ "init" });

	// Then
	EXPECT_TRUE(fs::exists(Root() / "demo/src/main.cpp"));
	EXPECT_TRUE(fs::exists(Root() / "here/anpcx.toml"));
	Fails({ "init" }, anpcx::ErrorKind::Environment);
	Fails({ "init", "bad name" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenAManifestProjectWhenEditingDependenciesThenRewritesTheManifest)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");

	// When
	Succeeds({ "add", "fmt@1.0", "zlib" });
	Succeeds({ "remove", "zlib" });
	const auto manifest = anpcx::ReadFile("anpcx.toml").value_or("");

	// Then
	EXPECT_TRUE(manifest.contains("fmt = \"1.0\""));
	EXPECT_FALSE(manifest.contains("zlib"));
	Fails({ "add" }, anpcx::ErrorKind::Usage);
	Fails({ "add", "@" }, anpcx::ErrorKind::Usage);
	Fails({ "remove", "absent" }, anpcx::ErrorKind::Environment);
}

TEST_F(Commands, GivenACMakeProjectWhenEditingDependenciesThenRefuses)
{
	// Given
	CMakeApp();

	// When
	const auto outcome = Execute({ "add", "fmt" });

	// Then
	ASSERT_FALSE(outcome.result.has_value());
	EXPECT_TRUE(outcome.result.error().message.contains("own manifest"));
}

TEST_F(Commands, GivenDependenciesWhenSyncingLockingAndUpdatingThenConanIsDriven)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");
	const auto nothing = Succeeds({ "sync" });
	Succeeds({ "add", "demo" });

	// When
	const auto synced = Succeeds({ "sync" });
	Succeeds({ "lock" });
	const auto updated = Succeeds({ "update" });

	// Then
	EXPECT_TRUE(nothing.contains("no dependencies"));
	EXPECT_TRUE(synced.contains("synced 1 direct"));
	EXPECT_TRUE(updated.contains("anpcx.lock"));
	Fails({ "lock", "--locked" }, anpcx::ErrorKind::Usage);
	SetEnvironment("FAKE_FAIL", "1");
	Fails({ "sync", "--refresh" }, anpcx::ErrorKind::Failed);
	Fails({ "lock" }, anpcx::ErrorKind::Failed);
}

TEST_F(Commands, GivenACMakeProjectWhenDevelopingThenEveryBuildCommandWorks)
{
	// Given
	CMakeApp("from the app", "enable_testing()\nadd_test(NAME t COMMAND app)\n");

	// When
	const auto built = Succeeds({ "build" });
	const auto json = Succeeds({ "build", "--json" });
	const auto ran = Succeeds({ "run" });
	const auto tested = Succeeds({ "test", "-j", "2" });
	const auto profiled = Succeeds({ "profile", "build" });
	const auto profileJson = Succeeds({ "profile", "build", "--json" });
	const auto cleaned = Succeeds({ "clean" });

	// Then
	EXPECT_TRUE(built.contains("anpcx: built in"));
	EXPECT_TRUE(json.contains("\"configured\""));
	EXPECT_TRUE(ran.contains("from the app"));
	EXPECT_TRUE(tested.contains("tests passed"));
	EXPECT_TRUE(profiled.contains("compiler cache"));
	EXPECT_TRUE(profileJson.contains("\"buildSeconds\""));
	EXPECT_TRUE(cleaned.contains("removed"));
	EXPECT_FALSE(fs::exists(Root() / ".anpcx/build"));
}

TEST_F(Commands, GivenASubdirectoryWhenBuildingThenNamesTheProjectRoot)
{
	// Given
	CMakeApp();
	fs::create_directories(Root() / ".git");
	fs::create_directories(Root() / "sub");
	fs::current_path(Root() / "sub");

	// When
	const auto built = Succeeds({ "build" });

	// Then
	EXPECT_TRUE(built.contains("anpcx: project " + Root().string()));
}

TEST_F(Commands, GivenFailingTestsOrNoCTestWhenTestingThenFails)
{
#ifdef _WIN32
	GTEST_SKIP() << "CTest shares a directory with CMake, so it cannot be hidden on its own";
#else
	// Given
	CMakeApp("x", "enable_testing()\nadd_test(NAME t COMMAND false)\n");

	// When
	const auto failing = Execute({ "test" });
	Hide({ "ctest" });
	const auto noCTest = Execute({ "test" });
	const auto reason = noCTest.result ? std::string{} : noCTest.result.error().message;

	// Then
	EXPECT_EQ(failing.result, 1);
	EXPECT_TRUE(reason.contains("ctest")) << reason;
#endif
}

TEST_F(Commands, GivenASingleFileWhenRunThenPassesArgumentsAndExitCode)
{
	// Given
	File("one.cpp", "#include <cstdio>\nint main(int, char** v) { std::puts(v[1]); return 5; }\n");

	// When
	const auto outcome = Execute({ "run", "one.cpp", "--", "argument" });

	// Then
	EXPECT_EQ(outcome.result, 5) << (outcome.result ? outcome.output : outcome.result.error().message);
	EXPECT_TRUE(outcome.output.contains("argument"));
	Fails({ "run", "one.cpp", "--target", "x" }, anpcx::ErrorKind::Usage);
	Fails({ "run", "one.cpp", "--preset", "x" }, anpcx::ErrorKind::Usage);
	Fails({ "run", "one.cpp", "--build-dir", "x" }, anpcx::ErrorKind::Usage);
	Fails({ "run", "absent.cpp" }, anpcx::ErrorKind::Environment);
}

TEST_F(Commands, GivenTheCacheWhenInspectedAndCleanedThenReportsAndRemovesIt)
{
	// Given
	File("cache/scripts/a/file", "12345");
	fs::create_symlink("file", Root() / "cache/scripts/a/link");
	Tool("ccache", "echo fake statistics\n");

	// When
	const auto json = Succeeds({ "version", "--json" });
	const auto stats = Succeeds({ "cache", "stats" });
	const auto cleaned = Succeeds({ "cache", "clean" });
	SetEnvironment("PATH", Root().string());
	const auto bare = Succeeds({ "cache", "stats" });

	// Then
	EXPECT_TRUE(json.contains("\"version\""));
	EXPECT_TRUE(stats.contains("fake statistics"));
	EXPECT_TRUE(cleaned.contains("cleared"));
	EXPECT_FALSE(fs::exists(Root() / "cache/scripts"));
	EXPECT_TRUE(bare.contains("ccache: not installed"));
	Fails({ "cache" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenAPartOfTheCacheThatCannotBeDeletedWhenCleanedThenSaysSoAndDeletesTheRest)
{
	// Given
	if (anpcx::test::IgnoresPermissions())
	{
		GTEST_SKIP() << "root ignores file permissions";
	}
	File("cache/scripts/a/file", "");
	File("cache/compilers/record", "gcc");
	fs::permissions(Root() / "cache/scripts/a", fs::perms::owner_read | fs::perms::owner_exec);

	// When
	const auto outcome = Execute({ "cache", "clean" });

	// Then
	ASSERT_FALSE(outcome.result.has_value());
	EXPECT_TRUE(outcome.result.error().message.contains("cannot clean")) << outcome.result.error().message;
	EXPECT_FALSE(fs::exists(Root() / "cache/compilers"));
	EXPECT_TRUE(fs::exists(Root() / "cache/use.lock"));
}

TEST_F(Commands, GivenMisuseWhenRunThenTheErrorKindMatches)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");

	// When
	const auto planned = Execute({ "test" });

	// Then
	EXPECT_EQ(planned.result.error().kind, anpcx::ErrorKind::NotImplemented);
	Fails({ "nonsense" }, anpcx::ErrorKind::Usage);
	Fails({ "build", "--with", "fmt" }, anpcx::ErrorKind::Usage);
	Fails({ "profile" }, anpcx::ErrorKind::Usage);
	Fails({ "test" }, anpcx::ErrorKind::NotImplemented);
	Fails({ "clean", "--build-dir", "x" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenAProtectedBuildDirectoryWhenCleanedThenFails)
{
	// Given
	if (anpcx::test::IgnoresPermissions())
	{
		GTEST_SKIP() << "root ignores file permissions";
	}
	CMakeApp();
	File(".anpcx/build/x/file", "");
	fs::permissions(Root() / ".anpcx/build/x", fs::perms::owner_read | fs::perms::owner_exec);

	// When
	const auto outcome = Execute({ "clean" });

	// Then
	EXPECT_FALSE(outcome.result.has_value());
}

TEST_F(Commands, GivenAnExistingSourceWhenInitializedThenItIsKept)
{
	// Given
	File("demo/src/main.cpp", "// mine\n");

	// When
	Succeeds({ "init", "demo" });

	// Then
	EXPECT_EQ(anpcx::ReadFile("demo/src/main.cpp"), "// mine\n");
}

TEST_F(Commands, GivenABrokenOrMissingCompilerWhenRunningDoctorThenItIsReported)
{
	// Given
	Tool("ccache", "exit 1\n");
	SetEnvironment("CXX", "anpcx-no-such-compiler");

	// When
	const auto outcome = Execute({ "doctor" });

	// Then
	EXPECT_EQ(outcome.result, 3);
}

TEST_F(Commands, GivenNoArgumentsWhenRunThenPrintsHelp)
{
	// Given
	const std::vector<std::string> arguments;

	// When
	const auto output = Execute(arguments).output;

	// Then
	EXPECT_TRUE(output.contains("usage: anpcx"));
}

TEST_F(Commands, GivenALockThatCannotBeTakenWhenCleaningOrSyncingThenNothingIsTouched)
{
	// Given
	fs::create_directories(Root() / "cache/use.lock"); // a directory cannot be opened for locking
	File("cache/scripts/kept", "");
	Succeeds({ "init", "app" });
	fs::create_directories(Root() / "app/.anpcx/lock");
	File("app/.anpcx/build/kept", "");

	// When, Then
	Fails({ "cache", "clean" }, anpcx::ErrorKind::Environment);
	fs::current_path(Root() / "app");
	Fails({ "clean" }, anpcx::ErrorKind::Environment);
	Fails({ "sync" }, anpcx::ErrorKind::Environment);
	Fails({ "add", "fmt" }, anpcx::ErrorKind::Environment);
	EXPECT_TRUE(fs::exists(Root() / "cache/scripts/kept"));
	EXPECT_TRUE(fs::exists(Root() / "app/.anpcx/build/kept"));
}

TEST_F(Commands, GivenAMultiConfigBuildWhenRunAndTestedThenUsesTheChosenConfiguration)
{
	// Given
	CMakeApp("unused", "enable_testing()\nadd_test(NAME app COMMAND app)\n");
	File("main.cpp", "#include <cstdio>\nint main() {\n#ifdef NDEBUG\nreturn 0;\n#else\nreturn 7;\n#endif\n}\n");
	SetEnvironment("CMAKE_GENERATOR", "Ninja Multi-Config");

	// When
	const auto release = Execute({ "run", "--release" });
	const auto debug = Execute({ "run", "--debug" });
	const auto tested = Execute({ "test", "--release" });

	// Then
	EXPECT_EQ(release.result.value_or(-1), 0) << release.output;
	EXPECT_EQ(debug.result.value_or(-1), 7) << debug.output;
	EXPECT_EQ(tested.result.value_or(-1), 0) << tested.output;
}

TEST_F(Commands, GivenAProjectWhenAskingForSupportOrAPlanThenNothingIsBuilt)
{
	// Given
	CMakeApp();
	File("meson.build", "project('app', 'cpp')\n");
	File("vcpkg.json", "{}");

	// When
	const auto support = Succeeds({ "support" });
	const auto supportJson = Succeeds({ "support", "--json" });
	const auto plan = Succeeds({ "plan", "--system", "meson", "--provider", "none" });
	const auto planJson = Succeeds({ "plan", "--json", "--generator", "Xcode" });
	const auto delegated = Succeeds({ "plan", "--preset", "p" });

	// Then
	EXPECT_TRUE(support.contains("conan"));
	EXPECT_TRUE(supportJson.contains("\"compilerCaches\""));
	EXPECT_TRUE(supportJson.contains("\"host\""));
	EXPECT_TRUE(plan.contains("left to the build"));
	EXPECT_TRUE(planJson.contains("Xcode"));
	EXPECT_TRUE(delegated.contains("delegated"));
	EXPECT_FALSE(fs::exists(Root() / ".anpcx"));
}

TEST_F(Commands, GivenAProviderWhenCreatingAProjectThenItIsKept)
{
	// Given
	const auto manifest = [](const std::string& name) { return anpcx::ReadFile(name + "/anpcx.toml").value_or(""); };

	// When
	Succeeds({ "init", "named", "--provider", "vcpkg" });
	Succeeds({ "init", "plain" });

	// Then
	EXPECT_TRUE(manifest("named").contains("[package]\nprovider = \"vcpkg\"\n"));
	EXPECT_FALSE(manifest("plain").contains("[package]"));
	Fails({ "init", "other", "--provider", "none" }, anpcx::ErrorKind::Usage);
	EXPECT_FALSE(fs::exists("other"));
}

TEST_F(Commands, GivenAFailedInstallWhenAddingThenTheManifestIsRestored)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");
	Succeeds({ "add", "demo" });
	const auto before = anpcx::ReadFile("anpcx.toml");
	const auto lock = anpcx::ReadFile("anpcx.lock");
	SetEnvironment("FAKE_FAIL", "1");

	// When
	Fails({ "add", "broken" }, anpcx::ErrorKind::Failed);
	const auto after = anpcx::ReadFile("anpcx.toml");
	Succeeds({ "add", "broken", "--no-sync" });

	// Then
	ASSERT_TRUE(lock.has_value()) << "adding installs and locks";
	EXPECT_EQ(after, before);
	EXPECT_EQ(anpcx::ReadFile("anpcx.lock"), lock);
	EXPECT_TRUE(anpcx::ReadFile("anpcx.toml").value_or("").contains("broken"));
}

TEST_F(Commands, GivenADependencyWhenTreeAndWhyRunThenTheResolvedGraphIsShown)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");
	Succeeds({ "add", "demo@1.0", "--no-sync" });

	// When: first from Conan, then from the environment `sync` installed
	const auto queried = Succeeds({ "tree" });
	Succeeds({ "sync" });
	const auto calls = CallCount();
	const auto cached = Succeeds({ "tree" });
	const auto json = Succeeds({ "tree", "--json" });
	const auto why = Succeeds({ "why", "deep" });

	// Then
	EXPECT_EQ(queried, "demo\n`-- demo 1.0\n");
	EXPECT_EQ(cached, queried);
	EXPECT_EQ(CallCount(), calls);
	EXPECT_TRUE(json.contains("\"nodes\"")) << json;
	EXPECT_EQ(why, "deep 1.0\nresolved by Conan with anpcx.lock\n");
}

TEST_F(Commands, GivenMisusedTreeOptionsWhenRunThenIsAUsageError)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");

	// When
	const auto empty = Succeeds({ "tree" });

	// Then
	EXPECT_TRUE(empty.contains("no dependencies managed by anpcx"));
	Fails({ "tree", "fmt" }, anpcx::ErrorKind::Usage);
	Fails({ "tree", "--json", "--invert" }, anpcx::ErrorKind::Usage);
	Fails({ "why" }, anpcx::ErrorKind::Usage);
	Fails({ "why", "fmt", "--invert" }, anpcx::ErrorKind::Usage);
	Fails({ "build", "--depth", "1" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenAProjectWhenBenchOptimizeAndToolchainRunThenTheyReport)
{
	// Given
	CMakeApp();
	SetEnvironment("XDG_CONFIG_HOME", (Root() / "config").string());
	SetEnvironment("CC", std::nullopt);
	SetEnvironment("CXX", std::nullopt);

	// When
	const auto listed = Succeeds({ "toolchain", "list", "--json" });
	const auto saved = Succeeds({ "bench", "build", "--runs", "2", "--warmup", "0", "--save", "base" });
	const auto clean = Succeeds({ "bench", "build", "--scenario", "clean", "--runs", "1", "--json" });
	const auto compared = Succeeds({ "bench", "build", "--runs", "1", "--baseline", "base" });
	const auto advice = Succeeds({ "optimize", "--build" });

	// Then
	EXPECT_TRUE(listed.contains("\"compiler\"")) << listed;
	EXPECT_TRUE(saved.contains("2 of 2 runs succeeded")) << saved;
	EXPECT_TRUE(clean.contains("\"build clean\"")) << clean;
	EXPECT_TRUE(compared.contains("against base")) << compared;
	EXPECT_FALSE(advice.empty());
	Succeeds({ "self", "version" });
	Fails({ "bench", "nothing" }, anpcx::ErrorKind::Usage);
	Fails({ "bench", "build", "--baseline", "missing" }, anpcx::ErrorKind::Usage);
	Fails({ "toolchain", "install", "rustc" }, anpcx::ErrorKind::Usage);
	Fails({ "toolchain", "remove", "ninja@0.0" }, anpcx::ErrorKind::Usage);
	Fails({ "build", "--runs", "2" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenAProjectWhenAskedWhyThenEachDecisionAndRebuildReasonIsNamed)
{
	// Given
	CMakeApp();
	SetEnvironment("CC", std::nullopt);
	SetEnvironment("CXX", std::nullopt);

	// When
	const auto before = Succeeds({ "why", "--rebuild" });
	Succeeds({ "build" });
	SetEnvironment("CXXFLAGS", "-DCHANGED");
	const auto after = Succeeds({ "why", "--rebuild" });
	const auto provider = Succeeds({ "why", "--provider" });
	const auto all = Succeeds({ "why", "--configuration", "--release", "--json" });

	// Then
	EXPECT_TRUE(before.contains("has not been configured")) << before;
	EXPECT_TRUE(after.contains("configure: CXXFLAGS changed")) << after;
	EXPECT_TRUE(provider.contains("provider: none")) << provider;
	EXPECT_TRUE(all.contains("named on the command line")) << all;
	Fails({ "why", "--rebuild", "demo" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenAGeneratedProjectWhenBenchedAndOptimizedThenScenariosAndSettingsWork)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");
	const auto manifest = anpcx::ReadFile("anpcx.toml").value_or("") + "[build]\ncache = false\n";
	File("demo/anpcx.toml", manifest);
	Tool("ccache", "exec \"$@\"\n");
	const auto time = fs::last_write_time("src/main.cpp");

	// When
	const auto incremental = Succeeds({ "bench", "build", "--scenario", "incremental", "--runs", "1" });
	const auto configure = Succeeds({ "bench", "build", "--scenario", "configure", "--runs", "1" });
	const auto compared = Succeeds({ "bench", "build", "--compare", "ninja,makefiles", "--runs", "1" });
	const auto advice = Succeeds({ "optimize" });
	const auto applied = Succeeds({ "optimize", "--apply", "cache-off" });

	// Then
	EXPECT_TRUE(incremental.contains("build incremental")) << incremental;
	EXPECT_EQ(fs::last_write_time("src/main.cpp"), time);
	EXPECT_TRUE(configure.contains("build configure")) << configure;
	EXPECT_TRUE(compared.contains("against build noop ninja")) << compared;
	EXPECT_TRUE(advice.contains("cache-off")) << advice;
	EXPECT_TRUE(anpcx::ReadFile("anpcx.toml").value_or("").contains("cache = true")) << applied;
	Fails({ "optimize", "--apply", "nothing" }, anpcx::ErrorKind::Usage);
}

TEST_F(Commands, GivenLooseSourcesWhenInitializedThenTheyAreUsedWhereTheyAre)
{
	// Given
	File("old/main.cpp", "#include \"util.h\"\n#include <cstdio>\n\nint main()\n{\n\tstd::puts(Name());\n}\n");
	File("old/lib/util.cpp", "#include \"util.h\"\nconst char* Name() { return \"old\"; }\n");
	File("old/headers/util.h", "const char* Name();\n");
	File("old/tests/test.cpp", "int main() {}\n");

	// When
	Succeeds({ "init", "old" });
	const auto text = anpcx::ReadFile("old/anpcx.toml").value_or("");
	fs::current_path(Root() / "old");

	// Then
	EXPECT_TRUE(text.contains("sources = [\n\t\"lib/util.cpp\",\n\t\"main.cpp\",\n]")) << text;
	EXPECT_TRUE(text.contains("include = [\n\t\"headers\",\n]")) << text;
	EXPECT_FALSE(fs::exists("src"));
	Succeeds({ "build" });
	Succeeds({ "build" });
}

TEST_F(Commands, GivenTwoProgramsWhenInitializedThenNothingIsWritten)
{
	// Given
	File("old/a.cpp", "int main() {}\n");
	File("old/b.cpp", "int main() {}\n");

	// When
	Fails({ "init", "old" }, anpcx::ErrorKind::Environment);

	// Then
	EXPECT_FALSE(fs::exists("old/anpcx.toml"));
}

TEST_F(Commands, GivenASkippedDirectoryUnderSrcWhenInitializedThenOnlyTheScannedFilesAreBuilt)
{
	// Given
	File("old/src/main.cpp", "int main() {}\n");
	File("old/src/tests/t.cpp", "int main() {}\n");

	// When
	Succeeds({ "init", "old" });
	fs::current_path(Root() / "old");

	// Then
	EXPECT_TRUE(anpcx::ReadFile("anpcx.toml").value_or("").contains("\"src/main.cpp\""));
	Succeeds({ "build" });
}

TEST_F(Commands, GivenACMakeProjectWhenInitializedThenItIsAdoptedWithoutReconfiguring)
{
	// Given
	CMakeApp();
	Succeeds({ "build" });

	// When
	Succeeds({ "init" });
	const auto rebuilt = Succeeds({ "build" });

	// Then
	EXPECT_TRUE(anpcx::ReadFile("anpcx.toml").value_or("").contains("mode = \"legacy\""));
	EXPECT_TRUE(rebuilt.contains("configure skipped")) << rebuilt;
}

TEST_F(Commands, GivenADetectedOnlyProjectWhenInitializedThenItIsRefused)
{
	// Given
	File("old/app.vcxproj", "");

	// When
	Fails({ "init", "old" }, anpcx::ErrorKind::NotImplemented);

	// Then
	EXPECT_FALSE(fs::exists("old/anpcx.toml"));
}

TEST_F(Commands, GivenSeveralTargetsWhenBuiltThenUsageRequirementsReachOnlyWhoTheyShould)
{
	// Given
	File("anpcx.toml", R"([project]
name = "calc"

[target.options]
type = "interface"
interface-include = ["options"]
interface-defines = ["A_IFACE=1"]

[target.math]
type = "static"
sources = ["lib/add.cpp"]
defines = ["A_PRIVATE"]
public-include = ["include"]
public-defines = ["A_PUBLIC"]
public-link = ["options"]
aliases = ["calc::math"]

[target.parts]
type = "object"
sources = ["lib/part.cpp"]

[target.greet]
type = "shared"
sources = ["lib/greet.cpp"]

[target.calc]
type = "executable"
sources = ["app"]
link = ["calc::math", "parts", "greet"]
compile-options = ["-DA_OPTION"]

[target.tool]
type = "executable"
sources = ["tool/main.cpp"]
link = ["math"]
)");
	File("options/options.h", "constexpr int Offset{ 1 };\n");
	File("include/add.h", "int Add(int a, int b);\n");
	File("lib/add.cpp", "#ifndef A_PRIVATE\n#error private\n#endif\n#include <add.h>\nint Add(int a, int b) { return a + b; }\n");
	File("lib/part.cpp", "int Part() { return 2; }\n");
	File("lib/greet.cpp", "int Greet() { return 3; }\n");
	File("app/main.cpp", R"(#if !defined(A_IFACE) || !defined(A_PUBLIC) || !defined(A_OPTION) || defined(A_PRIVATE)
#error usage requirements
#endif
#include <add.h>
#include <options.h>
int Part();
int Greet();
int main() { return Add(Part(), Greet()) == 5 ? Offset - 1 : 1; }
)");
	File("tool/main.cpp", "#ifdef A_OPTION\n#error leaked\n#endif\n#include <add.h>\nint main() { return Add(1, -1); }\n");

	// When, Then
	Succeeds({ "build" });
	Succeeds({ "run", "--target", "calc" });
}

TEST_F(Commands, GivenALegacyAndANativeDescriptionWhenSwitchingThenBothBuildsAreKept)
{
	// Given
	CMakeApp();
	File("anpcx.toml", "[project]\nname = \"native\"\n[target.other]\nsources = [\"other.cpp\"]\n");
	File("other.cpp", "int main() {}\n");

	// When
	Succeeds({ "build" });
	Succeeds({ "build", "--mode", "native" });
	Succeeds({ "build" });

	// Then
	const auto directories = std::distance(fs::directory_iterator{ ".anpcx/build" }, fs::directory_iterator{});
	EXPECT_EQ(directories, 2);
	EXPECT_FALSE(anpcx::ParseOptions(std::vector<std::string>{ "build", "--mode", "hybrid" }).has_value());
}

TEST_F(Commands, GivenAWrongTargetLinkWhenBuiltThenItIsNamed)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"x\"\n[target.x]\nsources = [\"x.cpp\"]\nlink = [\"gone\"]\n");
	File("x.cpp", "int main() {}\n");

	// When, Then
	Fails({ "build" }, anpcx::ErrorKind::Environment);
}

TEST_F(Commands, GivenAnotherProvidersLockfileWhenLockingThenItIsKept)
{
	// Given
	Succeeds({ "init", "demo" });
	fs::current_path(Root() / "demo");
	Succeeds({ "add", "demo" });
	const auto* const other = "{\"provider\": \"vcpkg\"}\n";
	File("demo/anpcx.lock", other);

	// When
	Succeeds({ "lock" });

	// Then
	EXPECT_EQ(anpcx::ReadFile("anpcx.lock"), other);
	EXPECT_TRUE(fs::exists("anpcx.conan.lock"));
}

TEST_F(Commands, GivenTwoCompilersWhenSwitchingAndCleaningThenOnlyTheCurrentOneIsRemoved)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"x\"\n[target.x]\nsources = [\"x.cpp\"]\ntest = true\n");
	File("x.cpp", "int main() {}\n");
	const auto first = anpcx::GetEnvironment("CXX");
	Succeeds({ "test" });
	const auto wrapper = Root() / "wrapper-c++";
	File("wrapper-c++", "#!/bin/sh\nexec c++ \"$@\"\n");
	fs::permissions(wrapper, fs::perms::owner_all);
	SetEnvironment("CXX", wrapper.string());

	// When
	Succeeds({ "build" });
	const auto again = Succeeds({ "build" });
	Succeeds({ "clean" });
	const auto left = std::distance(fs::directory_iterator{ ".anpcx/build" }, fs::directory_iterator{});
	SetEnvironment("CXX", first.empty() ? std::nullopt : std::optional{ first });
	const auto kept = Succeeds({ "build" });

	// Then
	EXPECT_TRUE(again.contains("configure skipped")) << again;
	EXPECT_EQ(left, 1);
	EXPECT_TRUE(kept.contains("configure skipped")) << kept;
	Succeeds({ "clean", "--all" });
	EXPECT_FALSE(fs::exists(".anpcx/build"));
}

TEST_F(Commands, GivenAProvidersNameWhenRunThenItsToolGetsEverythingAsWrittenAndNothingPrintsIt)
{
	// Given
	const auto calls = Root() / "calls";

	// When
	const auto added = Succeeds({ "conan", "remote", "add", "company", "https://example.invalid", "--force" });
	const auto login = Succeeds({ "conan", "remote", "login", "company", "user", "-p", "secret" });

	// Then
	const auto seen = anpcx::ReadFile(calls).value_or("");
	EXPECT_TRUE(seen.contains("remote add company https://example.invalid --force")) << seen;
	EXPECT_FALSE((added + login).contains("secret"));
}

TEST_F(Commands, GivenAToolsTableWhenItsNameIsRunOrTheProjectBuiltThenItGetsTheTable)
{
	// Given
	CMakeApp("x", "message(STATUS \"seen $ENV{FROM_TABLE} ${FROM_ARGS}\")\n");
	File(
	    "anpcx.toml",
	    "[project]\nname = \"x\"\n[systems.cmake]\nargs = [\"-DFROM_ARGS=argument\"]\n"
	    "env = { FROM_TABLE = \"variable\" }\n");

	// When
	const auto built = Succeeds({ "build" });
	File("anpcx.toml", "[project]\nname = \"x\"\n[generators.ninja]\nenv = { FROM_NINJA = \"mine\" }\n");
	// A stand-in, only once the real one has built.
	Tool("ninja", "echo \"ninja $* $FROM_NINJA\" > ninja.log\n");
	Succeeds({ "ninja", "--version", "-j", "1" });
	const auto log = anpcx::ReadFile("ninja.log").value_or("");
	File("anpcx.toml", "[project]\nname = \"x\"\n[caches.ccache]\nargs = []\n");
	const auto unknown = Execute({ "build" });
	File("anpcx.toml", "[project]\nname = \"x\"\n[generators.scons]\n");
	const auto absent = Execute({ "build" });
	SetEnvironment("FROM_TABLE", std::nullopt);

	// Then
	EXPECT_TRUE(built.contains("seen variable argument")) << built;
	EXPECT_EQ(log, "ninja --version -j 1 mine\n");
	EXPECT_TRUE(unknown.result.error().message.contains("args"));
	EXPECT_TRUE(absent.result.error().message.contains("scons"));
}

TEST_F(Commands, GivenATableForEveryCompilerWhenBuiltThenOnlyItsCompilersTableApplies)
{
	// Given
	CMakeApp("x", "message(STATUS \"seen=$ENV{WHO_gcc}$ENV{WHO_clang}$ENV{WHO_appleclang}$ENV{WHO_msvc}$ENV{WHO_clangcl}=\")\n");
	std::string manifest{ "[project]\nname = \"x\"\n" };
	for (const auto* const id : { "gcc", "clang", "appleclang", "msvc", "clang-cl" })
	{
		auto variable = std::string{ id };
		std::erase(variable, '-');
		manifest += "[compilers." + std::string{ id } + "]\nenv = { WHO_" + variable + " = \"1\" }\n";
	}
	File("anpcx.toml", manifest);

	// When
	const auto built = Succeeds({ "build" });
	for (const auto* const variable : { "WHO_gcc", "WHO_clang", "WHO_appleclang", "WHO_msvc", "WHO_clangcl" })
	{
		SetEnvironment(variable, std::nullopt);
	}

	// Then
	EXPECT_TRUE(built.contains("seen=1=")) << built;
}

TEST_F(Commands, GivenAProvidersEnvWhenItsToolIsRunThenTheToolSeesIt)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"x\"\n[providers.conan]\nenv = { FROM_PROVIDER = \"seen\" }\n");
	Tool("conan", "echo \"$FROM_PROVIDER $*\" > conan.log\n");

	// When
	Succeeds({ "conan", "remote", "list" });

	// Then
	EXPECT_EQ(anpcx::ReadFile("conan.log").value_or(""), "seen remote list\n");
}
