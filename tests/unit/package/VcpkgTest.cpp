#include <cli/Commands.h>

#include <TestSupport.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <application/BuildService.h>

#include <build/systems/cmake/Build.h>
#include <package/providers/vcpkg/Vcpkg.h>
#include <platform/Host.h>

namespace
{
	namespace fs = std::filesystem;

	// A stand-in toolchain that records what CMake was told; real CMake runs it.
	class Vcpkg : public anpcx::test::VcpkgSandboxTest
	{
	protected:
		void SetUp() override
		{
			CMakeApp(
			    "x",
			    "if(NOT FROM_VCPKG)\nmessage(FATAL_ERROR \"no vcpkg\")\nendif()\n"
			    "if(VCPKG_CHAINLOAD_TOOLCHAIN_FILE)\ninclude(${VCPKG_CHAINLOAD_TOOLCHAIN_FILE})\nendif()\n");
			File("vcpkg.json", "{}");
		}

		anpcx::Result<anpcx::BuildResult> Run(const anpcx::BuildOptions& options = { .toolOutput = anpcx::OutputRouting::Stderr })
		{
			return anpcx::Build(anpcx::DefaultComponents(), *anpcx::FindProject(anpcx::DefaultComponents(), Root()), options);
		}
	};

	// The dependencies of an anpcx.toml project, which anpcx installs itself.
	class Declared : public anpcx::test::VcpkgSandboxTest
	{
	protected:
		[[nodiscard]] anpcx::PrepareRequest Request(const std::string& version = "*") const
		{
			return { .source = anpcx::DeclaredRequirements{ { { .name = "demo", .version = version } } },
				     .settings = { { "triplet", { "x64-test" } } },
				     .root = Root(),
				     .directory = Root() / "state",
				     .lockfile = Root() / "anpcx.lock" };
		}

		static std::vector<std::string> Definitions(const anpcx::PackageEnvironment& environment)
		{
			const auto* const file = std::get_if<anpcx::ToolchainFile>(&environment.integration);
			return (file != nullptr) ? file->definitions : std::vector<std::string>{};
		}
	};
}

TEST_F(Vcpkg, GivenAVcpkgManifestWhenBuiltThenCMakeUsesItsToolchainAndTheUsersOwn)
{
	// Given
	File("mine.cmake", "file(WRITE \"${CMAKE_SOURCE_DIR}/chained\" \"\")\n");

	// When
	const auto report = Run({ .definitions = { "CMAKE_TOOLCHAIN_FILE=mine.cmake" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_TRUE(fs::exists(Root() / "chained"));
}

TEST_F(Vcpkg, GivenTheUsersOwnVcpkgToolchainWhenBuiltThenItIsNotReplaced)
{
	// Given
	File("own/vcpkg.cmake", "set(FROM_VCPKG 1)\n");
	SetEnvironment("VCPKG_ROOT", (Root() / "nowhere").string());

	// When
	const auto report =
	    Run({ .definitions = { "CMAKE_TOOLCHAIN_FILE=" + (Root() / "own/vcpkg.cmake").string() },
	          .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}

TEST_F(Vcpkg, GivenWhatVcpkgCannotDoWhenBuiltThenSaysSo)
{
	// Given
	SetEnvironment("VCPKG_ROOT", std::nullopt);
	Hide({ "vcpkg" });

	// When
	const auto absent = Run({ .components = { .provider = "vcpkg" } });
	const auto offline =
	    Run({ .components = { .provider = "vcpkg" }, .policies = { .network = anpcx::NetworkPolicy::Offline } });
	const auto unknown = Run({ .components = { .provider = "apt" } });
	const auto conan = Run({ .components = { .provider = "conan" } });
	const auto system = Run({ .components = { .system = "bazel" } });
	const auto meson = Run({ .components = { .system = "meson" } });

	// Then
	EXPECT_TRUE(absent.error().message.contains("VCPKG_ROOT"));
	EXPECT_EQ(offline.error().kind, anpcx::ErrorKind::NotImplemented);
	EXPECT_EQ(unknown.error().kind, anpcx::ErrorKind::Usage);
	EXPECT_FALSE(conan.has_value());
	EXPECT_FALSE(system.has_value());
	EXPECT_FALSE(meson.has_value());
}

TEST_F(Vcpkg, GivenOnlyVcpkgOnThePathWhenLookedForThenItsToolchainIsFound)
{
	// Given
	SetEnvironment("VCPKG_ROOT", std::nullopt);
	const auto program = Tool("vcpkg", "true\n");
	File("tools/scripts/buildsystems/vcpkg.cmake", "");

	// When
	const auto toolchain = anpcx::FindVcpkgToolchain();

	// Then
	EXPECT_EQ(toolchain, program.parent_path() / "scripts/buildsystems/vcpkg.cmake");
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Vcpkg, GivenAVcpkgProjectWhenSyncedAndLockedThenItsOwnManifestIsUsed)
{
	// Given
	const auto execute = [](const std::vector<std::string>& arguments) {
		return anpcx::RunCommand(*anpcx::ParseOptions(arguments));
	};

	// When
	const auto sync = execute({ "sync", "--provider", "vcpkg" });
	const auto unpinned = execute({ "build", "--locked" });
	const auto lock = execute({ "lock" });
	const auto calls = CallCount();
	const auto again = execute({ "lock" });
	const auto kept = CallCount();
	const auto pinned = execute({ "sync", "--locked" });
	const auto update = execute({ "update" });
	const auto preset = execute({ "sync", "--preset", "p", "--release" });

	// Then
	ASSERT_TRUE(sync.has_value()) << sync.error().message;
	EXPECT_TRUE(fs::exists(Root() / ".anpcx/build/default/vcpkg_installed/vcpkg/status")) << "where CMake looks";
	ASSERT_FALSE(unpinned.has_value());
	EXPECT_TRUE(unpinned.error().message.contains("baseline"));
	EXPECT_TRUE(lock.has_value() && again.has_value() && pinned.has_value() && update.has_value());
	EXPECT_EQ(calls, kept) << "a pinned manifest is left alone";
	EXPECT_EQ(preset.error().kind, anpcx::ErrorKind::NotImplemented);
	EXPECT_FALSE(fs::exists(Root() / "anpcx.lock"));
}

TEST_F(Vcpkg, GivenADetectedManifestWhenVcpkgIsMissingThenItIsNotSkipped)
{
	// Given
	SetEnvironment("VCPKG_ROOT", std::nullopt);
	Hide({ "vcpkg" });

	// When
	const auto report = Run();

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_TRUE(report.error().message.contains("--provider none"));
}

TEST_F(Vcpkg, GivenAPresetWhenBuiltThenVcpkgIsAddedUnlessThePresetHasIt)
{
	// Given
	File("own/vcpkg.cmake", "set(FROM_VCPKG 1)\n");
	File(
	    "CMakePresets.json",
	    R"({"version":6,"configurePresets":[{"name":"plain","generator":"Ninja"},)"
	    R"({"name":"has","generator":"Ninja","toolchainFile":"own/vcpkg.cmake"}]})");

	// When
	const auto added = Run({ .preset = "plain", .toolOutput = anpcx::OutputRouting::Stderr });
	SetEnvironment("VCPKG_ROOT", (Root() / "nowhere").string());
	const auto kept = Run({ .preset = "has", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	EXPECT_TRUE(added.has_value()) << added.error().message;
	EXPECT_TRUE(kept.has_value()) << kept.error().message;
}

TEST_F(Declared, GivenDependenciesWhenPreparedThenTheyAreInstalledLockedAndLinkedByTheirUsage)
{
	// Given
	const auto request = Request();

	// When
	const auto environment = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_TRUE(environment.has_value()) << environment.error().message;
	ASSERT_EQ(environment->targets.size(), 1U);
	EXPECT_EQ(environment->targets.front().findName, "Demo");
	EXPECT_EQ(environment->targets.front().target, "Demo::demo");
	EXPECT_EQ(environment->targets.front().findArguments, (std::vector<std::string>{ "CONFIG", "REQUIRED" }));
	const auto definitions = Definitions(*environment);
	EXPECT_TRUE(std::ranges::contains(definitions, "VCPKG_MANIFEST_MODE=OFF")) << "CMake must not install again";
	EXPECT_TRUE(std::ranges::contains(definitions, "VCPKG_TARGET_TRIPLET=x64-test"));
	EXPECT_TRUE(anpcx::ReadFile(request.lockfile).value_or("").contains("\"baseline\": \"first\""));
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Declared, GivenNothingChangedWhenPreparedAgainThenVcpkgDoesNotRun)
{
	if (anpcx::CurrentHost() == anpcx::HostOS::Windows)
	{
		GTEST_SKIP() << "vcpkg finds its compiler itself there, so it always runs";
	}
	// Given
	auto request = Request();
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request).has_value());
	const auto installed = CallCount();

	// When
	const auto reused = anpcx::VcpkgProvider::Prepare(request);
	const auto afterReuse = CallCount();
	File("vcpkg/triplets/x64-test.cmake", "changed");
	const auto otherTriplet = anpcx::VcpkgProvider::Prepare(request);
	const auto afterChange = CallCount();
	File("state/deps/vcpkg/x64-test/anpcx-deps.json", "damaged");
	const auto damaged = anpcx::VcpkgProvider::Prepare(request);
	const auto afterDamage = CallCount();
	request.reuse = anpcx::ReusePolicy::Refresh;
	const auto refreshed = anpcx::VcpkgProvider::Prepare(request);
	const auto afterRefresh = CallCount();
	request.reuse = anpcx::ReusePolicy::Reuse;
	SetEnvironment("VCPKG_OVERLAY_PORTS", "ports"); // can read anything, so it is never skipped
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request).has_value());
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request).has_value());

	// Then
	ASSERT_TRUE(reused.has_value() && otherTriplet.has_value() && damaged.has_value() && refreshed.has_value());
	EXPECT_EQ(reused->status, anpcx::EnvironmentStatus::Reused);
	EXPECT_EQ(reused->targets.front().target, "Demo::demo");
	EXPECT_EQ(afterReuse, installed);
	EXPECT_EQ(afterChange, afterReuse + 1);
	EXPECT_EQ(afterDamage, afterChange + 1);
	EXPECT_EQ(afterRefresh, afterDamage + 1);
	EXPECT_EQ(CallCount(), afterRefresh + 2);
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Declared, GivenALockPolicyWhenPreparedThenTheLockfileDecides)
{
	// Given
	auto locked = Request();
	locked.lockPolicy = anpcx::LockPolicy::Locked;
	auto offline = Request();
	offline.network = anpcx::NetworkPolicy::Offline;

	// When
	const auto missing = anpcx::VcpkgProvider::Prepare(locked);
	const auto offlineUnlocked = anpcx::VcpkgProvider::Prepare(offline);
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(Request()).has_value());
	SetEnvironment("FAKE_BASELINE", "second");
	const auto same = anpcx::VcpkgProvider::Prepare(locked);
	offline.reuse = anpcx::ReusePolicy::Refresh;
	const auto offlineLocked = anpcx::VcpkgProvider::Prepare(offline);
	const auto offlineCall = Calls();
	locked.source = anpcx::DeclaredRequirements{ { { .name = "demo", .version = "1.0" } } };
	const auto changed = anpcx::VcpkgProvider::Prepare(locked);

	// Then
	EXPECT_TRUE(missing.error().message.contains("anpcx lock"));
	EXPECT_TRUE(offlineUnlocked.error().message.contains("--offline needs"));
	EXPECT_TRUE(same.has_value());
	EXPECT_TRUE(offlineLocked.has_value());
	EXPECT_TRUE(offlineCall.contains("--no-downloads --only-binarycaching"));
	ASSERT_FALSE(changed.has_value());
	EXPECT_EQ(changed.error().kind, anpcx::ErrorKind::Failed);
	EXPECT_TRUE(anpcx::ReadFile(Root() / "anpcx.lock").value_or("").contains("first")) << "a lock keeps its baseline";
}

TEST_F(Declared, GivenALockfileWhenLockedOrUpdatedThenOnlyUpdatingMovesTheBaseline)
{
	// Given
	const auto lock = [&](const anpcx::PinPolicy pins) {
		return anpcx::VcpkgProvider::Lock({ .prepare = Request(), .pins = pins });
	};
	const auto baseline = [&](const std::string_view name) {
		return anpcx::ReadFile(Root() / "anpcx.lock").value_or("").contains(name);
	};
	ASSERT_TRUE(lock(anpcx::PinPolicy::Keep).has_value());

	// When
	SetEnvironment("FAKE_BASELINE", "second");
	const auto kept = lock(anpcx::PinPolicy::Keep);
	const auto isKept = baseline("first");
	const auto updated = lock(anpcx::PinPolicy::Resolve);
	const auto isMoved = baseline("second");
	SetEnvironment("FAKE_FAIL", "1");
	const auto failed = lock(anpcx::PinPolicy::Keep);

	// Then
	EXPECT_TRUE(kept.has_value() && updated.has_value());
	EXPECT_TRUE(isKept && isMoved);
	EXPECT_FALSE(failed.has_value());
	EXPECT_TRUE(baseline("second")) << "a failed resolution leaves the lockfile alone";
}

TEST_F(Declared, GivenALockfileThatIsNotVcpkgsWhenReadThenRefuses)
{
	for (const auto* const text : { R"({"version":"0.5"})", "nonsense", R"({"provider":"vcpkg"})" })
	{
		// Given
		File("anpcx.lock", text);

		// When
		const auto environment = anpcx::VcpkgProvider::Prepare(Request());

		// Then
		ASSERT_FALSE(environment.has_value()) << text;
		EXPECT_TRUE(environment.error().message.contains("anpcx update"));
		EXPECT_EQ(anpcx::ReadFile(Root() / "anpcx.lock"), text);
	}
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Declared, GivenAPortWithoutAUsageFileWhenPreparedThenWhatVcpkgPrintsIsUsed)
{
	// Given
	SetEnvironment("FAKE_NO_USAGE", "1");

	// When
	const auto silent = anpcx::VcpkgProvider::Prepare(Request());
	SetEnvironment(
	    "FAKE_PRINTED",
	    "demo provides CMake targets:\n\n  # this is heuristically generated\n  find_package(Guess CONFIG REQUIRED)\n"
	    "  target_link_libraries(main PRIVATE Guess::guess)");
	const auto printed = anpcx::VcpkgProvider::Prepare(Request());
	auto request = Request();
	request.network = anpcx::NetworkPolicy::Offline;
	request.reuse = anpcx::ReusePolicy::Refresh;
	File("calls", "");
	const auto offline = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_FALSE(silent.has_value());
	EXPECT_EQ(silent.error().kind, anpcx::ErrorKind::NotImplemented);
	ASSERT_TRUE(printed.has_value()) << printed.error().message;
	ASSERT_EQ(printed->targets.size(), 1U);
	EXPECT_EQ(printed->targets.front().target, "Guess::guess");
	ASSERT_TRUE(offline.has_value()) << offline.error().message;
	const auto calls = Calls();
	auto restricted = std::ptrdiff_t{ 0 };
	for (auto at = calls.find("--no-downloads"); at != std::string::npos; at = calls.find("--no-downloads", at + 1))
	{
		++restricted;
	}
	EXPECT_EQ(restricted, CallCount()) << "asking for the usage must stay offline too";
}

TEST_F(Declared, GivenSettingsWhenPreparedThenVcpkgGetsThem)
{
	// Given
	auto request = Request();
	request.settings["host-triplet"] = { "arm64-test" };
	request.settings["overlay-ports"] = { "ports", "more" };

	// When
	const auto environment = anpcx::VcpkgProvider::Prepare(request);
	const auto calls = Calls();
	request.settings["triplets"] = { "typo" };
	const auto unknown = anpcx::VcpkgProvider::Prepare(request);
	request.settings = { { "triplet", { "../x" } } };
	const auto path = anpcx::VcpkgProvider::Prepare(request);
	request.settings = {};
	request.integration = anpcx::ToolchainRequest{ .user = "x/vcpkg.cmake" };
	const auto own = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_TRUE(environment.has_value()) << environment.error().message;
	EXPECT_TRUE(calls.contains("--host-triplet=arm64-test"));
	EXPECT_TRUE(calls.contains("--overlay-ports=" + (Root() / "ports").string()));
	EXPECT_TRUE(calls.contains("--overlay-ports=" + (Root() / "more").string()));
	EXPECT_TRUE(unknown.error().message.contains("triplets"));
	EXPECT_FALSE(path.has_value());
	EXPECT_EQ(own.error().kind, anpcx::ErrorKind::Usage);
}

TEST_F(Declared, GivenAVcpkgWithoutItsProgramWhenPreparedThenSaysHowToGetIt)
{
	// Given
	fs::remove(Root() / "vcpkg/vcpkg");
	fs::remove(Root() / "vcpkg/vcpkg.exe");

	// When
	const auto environment = anpcx::VcpkgProvider::Prepare(Request());

	// Then
	ASSERT_FALSE(environment.has_value());
	EXPECT_TRUE(environment.error().message.contains("bootstrap-vcpkg"));
}

TEST_F(Declared, GivenANativeProjectWithSettingsWhenPreparedThenCMakesVcpkgGetsThem)
{
	// Given
	auto request = Request();
	request.source = anpcx::NativeManifest{ File("vcpkg.json", "{}") };
	request.settings["overlay-triplets"] = { "a", "b" };

	// When
	const auto environment = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_TRUE(environment.has_value()) << environment.error().message;
	const auto definitions = Definitions(*environment);
	EXPECT_TRUE(std::ranges::contains(definitions, "VCPKG_TARGET_TRIPLET=x64-test"));
	EXPECT_TRUE(
	    std::ranges::contains(
	        definitions, "VCPKG_OVERLAY_TRIPLETS=" + (Root() / "a").generic_string() + ";" + (Root() / "b").generic_string()));
	EXPECT_EQ(CallCount(), 0) << "CMake runs vcpkg";
}

TEST(VcpkgVersion, GivenAVersionWhenReadThenOnlyWhatVcpkgCanExpressIsAccepted)
{
	// Given
	const auto read = [](const std::string& version) {
		return anpcx::ParseVcpkgVersion({ .name = "demo", .version = version });
	};

	// When
	const auto any = read("*");
	const auto minimum = read(">= 1.2");
	const auto exact = read("1.2.3");

	// Then
	ASSERT_TRUE(any.has_value() && minimum.has_value() && exact.has_value());
	EXPECT_TRUE(any->value.empty());
	EXPECT_TRUE(minimum->isMinimum && (minimum->value == "1.2"));
	EXPECT_TRUE(!exact->isMinimum && (exact->value == "1.2.3"));
	for (const auto* const range : { "^1", "~1.2", ">=1 <2", "1.*", ">=" })
	{
		EXPECT_FALSE(read(range).has_value()) << range;
	}
}

TEST(VcpkgUsage, GivenUsageTextsWhenReadThenTheFirstSuggestionIsTaken)
{
	// Given
	const auto targets = [](const std::string_view usage) {
		std::string names;
		for (const auto& target : anpcx::ParseVcpkgUsage(usage))
		{
			names += target.findName + ">" + target.target + " ";
		}
		return names;
	};

	// When
	const auto alternative = targets(
	    "find_package(fmt CONFIG REQUIRED)\ntarget_link_libraries(main PRIVATE fmt::fmt)\n\n"
	    "# Or use the header-only version\nfind_package(fmt CONFIG REQUIRED)\n"
	    "target_link_libraries(main PRIVATE fmt::fmt-header-only)\n");
	const auto several = targets(
	    "find_package(OpenSSL REQUIRED)\ntarget_link_libraries(main PRIVATE OpenSSL::SSL)\n"
	    "target_link_libraries(main PRIVATE OpenSSL::Crypto)\n");
	const auto headers = targets("find_package(Stb REQUIRED)\ntarget_include_directories(main PRIVATE ${Stb_INCLUDE_DIR})\n");
	const auto expression = targets("find_package(a)\ntarget_link_libraries(main PRIVATE $<IF:1,a,b>)\n");

	// Then
	EXPECT_EQ(alternative, "fmt>fmt::fmt ");
	EXPECT_EQ(several, "OpenSSL>OpenSSL::SSL OpenSSL>OpenSSL::Crypto ");
	EXPECT_EQ(headers, "Stb>anpcx-Stb ");
	EXPECT_EQ(expression, "");
	EXPECT_EQ(targets("no CMake here"), "");
}

TEST_F(Declared, GivenExactResolutionWhenADependencyLeavesAChoiceThenVcpkgIsNotRun)
{
	// Given
	auto request = Request(">=1.0");
	request.resolution = anpcx::ResolutionMode::Exact;

	// When
	const auto locked = anpcx::VcpkgProvider::Lock({ .prepare = request });

	// Then
	EXPECT_FALSE(locked.has_value());
	ASSERT_FALSE(anpcx::VcpkgProvider::Sync(request).has_value());
	EXPECT_EQ(CallCount(), 0);
}

TEST(VcpkgStatus, GivenInstalledPackagesWhenReadThenFeaturesAndHostToolsAreResolved)
{
	// Given
	const auto* const status = "Package: png\nVersion: 1.6\nPort-Version: 1\nDepends: tool:x64-linux, zlib (linux)\n"
	                           "Architecture: arm64-osx\nStatus: install ok installed\n\n"
	                           "Package: png\nFeature: apng\nDepends: png[core, extra]:arm64-osx, extra[a,b]\n"
	                           "Architecture: arm64-osx\nStatus: install ok installed\n\n"
	                           "Package: zlib\nVersion: 1.3\nArchitecture: arm64-osx\nStatus: install ok installed\n\n"
	                           "Package: extra\nVersion: 2\nArchitecture: arm64-osx\nStatus: install ok installed\n\n"
	                           "Package: tool\nVersion: 3\nArchitecture: x64-linux\nStatus: install ok installed\n\n"
	                           "Package: gone\nVersion: 4\nArchitecture: arm64-osx\nStatus: install ok installed\n\n"
	                           "Package: gone\nArchitecture: arm64-osx\nStatus: purge ok not-installed\n";
	const std::vector<std::string> direct{ "png" };

	// When
	const auto graph = anpcx::ParseVcpkgStatus(status, "arm64-osx", direct);

	// Then
	ASSERT_EQ(graph.nodes.size(), 5); // the project, extra, png, tool, zlib
	EXPECT_EQ(graph.nodes[0].dependencies, (std::vector<std::size_t>{ 2 }));
	EXPECT_EQ(graph.nodes[2].version, "1.6#1");
	EXPECT_EQ(graph.nodes[2].dependencies, (std::vector<std::size_t>{ 1, 3, 4 }));
	EXPECT_TRUE(graph.nodes[3].isBuildTool);
}

TEST(VcpkgUsage, GivenAHeaderOnlyPortWhenParsedThenItsVariableNamesTheHeaders)
{
	// Given
	const auto* const usage =
	    "    find_package(Stb REQUIRED)\n    target_include_directories(main PRIVATE ${Stb_INCLUDE_DIR})\n";

	// When
	const auto targets = anpcx::ParseVcpkgUsage(usage);

	// Then
	ASSERT_EQ(targets.size(), 1U);
	EXPECT_EQ(targets.front().target, "anpcx-Stb");
	EXPECT_EQ(targets.front().includeVariable, "Stb_INCLUDE_DIR");
	EXPECT_TRUE(anpcx::ParseVcpkgUsage("find_package(X)\ntarget_include_directories(m PRIVATE ${a;b})\n").empty());
}
