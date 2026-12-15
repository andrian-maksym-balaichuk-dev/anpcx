#include <cli/Commands.h>

#include <TestSupport.h>

#include <core/Hash.h>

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
				     .settings = { { "triplet", "x64-test" } },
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
	EXPECT_FALSE(offline.has_value());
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
	request.settings["host-triplet"] = "arm64-test";
	request.settings["overlay-ports"] = { "ports", "more" };

	// When
	const auto environment = anpcx::VcpkgProvider::Prepare(request);
	const auto calls = Calls();
	request.settings["triplets"] = { "typo" };
	const auto unknown = anpcx::VcpkgProvider::Prepare(request);
	request.settings = { { "triplet", "../x" } };
	const auto path = anpcx::VcpkgProvider::Prepare(request);
	request.settings = anpcx::ProviderSettings::object();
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

TEST_F(Declared, GivenPortSettingsWhenPreparedThenTheManifestCarriesThemAndLockedNoticesAChange)
{
	// Given
	auto request = Request();
	request.settings["ports"]["demo"] = { { "features", { "extra" } }, { "default-features", false } };
	request.settings["overrides"] = { { { "name", "deep" }, { "version", "2.0" } } };

	// When
	const auto environment = anpcx::VcpkgProvider::Prepare(request);
	const auto manifest = anpcx::ReadFile(Root() / "state/deps/vcpkg/x64-test/vcpkg.json").value_or("");
	request.lockPolicy = anpcx::LockPolicy::Locked;
	const auto same = anpcx::VcpkgProvider::Prepare(request);
	request.settings["ports"]["demo"]["features"] = { "other" };
	const auto changed = anpcx::VcpkgProvider::Prepare(request);
	request.settings["ports"] = { { "absent", { { "host", true } } } };
	const auto unknown = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_TRUE(environment.has_value()) << environment.error().message;
	EXPECT_TRUE(manifest.contains("\"extra\"") && manifest.contains("\"default-features\": false")) << manifest;
	EXPECT_TRUE(manifest.contains("\"2.0\""));
	EXPECT_TRUE(same.has_value());
	ASSERT_FALSE(changed.has_value());
	EXPECT_TRUE(changed.error().message.contains("changed"));
	EXPECT_TRUE(unknown.error().message.contains("absent"));
}

TEST_F(Declared, GivenANativeProjectWhenOfflineThenInstallsItselfAndTurnsCMakesRunOffUntilOnline)
{
	// Given
	auto request = Request();
	request.source = anpcx::NativeManifest{ File("vcpkg.json", "{}") };
	request.buildDirectory = Root() / "build";
	request.network = anpcx::NetworkPolicy::Offline;

	// When
	const auto offline = anpcx::VcpkgProvider::Prepare(request);
	const auto calls = Calls();
	File("build/CMakeCache.txt", "ANPCX_VCPKG_OFFLINE:UNINITIALIZED=ON\nVCPKG_MANIFEST_FEATURES:STRING=tools;gui\n");
	request.network = anpcx::NetworkPolicy::Online;
	const auto online = anpcx::VcpkgProvider::Prepare(request);
	request.reuse = anpcx::ReusePolicy::Refresh;
	const auto refreshed = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_TRUE(offline.has_value()) << offline.error().message;
	EXPECT_TRUE(calls.contains("--no-downloads") && calls.contains("--only-binarycaching")) << calls;
	EXPECT_TRUE(std::ranges::contains(Definitions(*offline), "VCPKG_MANIFEST_INSTALL=OFF"));
	ASSERT_TRUE(online.has_value() && refreshed.has_value());
	EXPECT_TRUE(std::ranges::contains(Definitions(*online), "VCPKG_MANIFEST_INSTALL=ON"));
	EXPECT_TRUE(Calls().contains("--x-feature=tools") && Calls().contains("--x-feature=gui"));
}

TEST_F(Declared, GivenAHandFormattedManifestWhenUpdatedThenOnlyItsBaselineChanges)
{
	// Given
	const std::string before = "{\n    \"dependencies\": [ \"demo\" ],\n\n    \"builtin-baseline\": \"old\"\n}\n";
	auto request = Request();
	request.source = anpcx::NativeManifest{ File("vcpkg.json", before) };

	// When
	const auto kept = anpcx::VcpkgProvider::Lock({ .prepare = request });
	const auto unchanged = anpcx::ReadFile(Root() / "vcpkg.json");
	const auto updated = anpcx::VcpkgProvider::Lock({ .prepare = request, .pins = anpcx::PinPolicy::Resolve });
	const auto after = anpcx::ReadFile(Root() / "vcpkg.json");
	SetEnvironment("FAKE_FAIL", "1");
	const auto failed = anpcx::VcpkgProvider::Lock({ .prepare = request, .pins = anpcx::PinPolicy::Resolve });

	// Then
	ASSERT_TRUE(kept.has_value() && updated.has_value());
	EXPECT_EQ(unchanged, before);
	auto expected = before;
	expected.replace(expected.find("old"), 3, "first");
	EXPECT_EQ(after, expected);
	EXPECT_FALSE(failed.has_value());
	EXPECT_EQ(anpcx::ReadFile(Root() / "vcpkg.json"), expected);
}

TEST_F(Declared, GivenADisabledDefaultRegistryWhenUpdatedThenNoPublicBaselineIsAdded)
{
	// Given
	const std::string manifest = "{ \"dependencies\": [ \"demo\" ] }\n";
	const std::string configuration =
	    "{ \"default-registry\": null, \"registries\": [ { \"kind\": \"git\", \"baseline\": \"abc\" } ] }\n";
	auto request = Request();
	request.source = anpcx::NativeManifest{ File("vcpkg.json", manifest) };
	File("vcpkg-configuration.json", configuration);

	// When
	const auto updated = anpcx::VcpkgProvider::Lock({ .prepare = request, .pins = anpcx::PinPolicy::Resolve });

	// Then
	ASSERT_TRUE(updated.has_value()) << updated.error().message;
	EXPECT_EQ(updated->value_or(anpcx::LockResult{}).lockfile, Root() / "vcpkg-configuration.json");
	EXPECT_EQ(anpcx::ReadFile(Root() / "vcpkg.json"), manifest);
	EXPECT_EQ(anpcx::ReadFile(Root() / "vcpkg-configuration.json"), configuration);
}

TEST_F(Declared, GivenSettingsOfTheWrongShapeWhenPreparedThenRefuses)
{
	for (const auto* const text : { R"({"ports": 1})", R"({"ports": {"demo": {"host": "yes"}}})",
	                                R"({"ports": {"demo": 1}})", R"({"default-registry": {"kind": "git"}})",
	                                R"({"overlay-ports": [1]})", R"({"env": "x"})", R"({"env": {"A": 1}})" })
	{
		// Given
		auto request = Request();
		request.settings = anpcx::ProviderSettings::parse(text);

		// When
		const auto environment = anpcx::VcpkgProvider::Prepare(request);

		// Then
		EXPECT_FALSE(environment.has_value()) << text;
	}
}

TEST_F(Declared, GivenAPortOfHeadersWhenMesonAsksThenItHasAModuleByItsName)
{
	// Given
	auto request = Request();
	request.integration = anpcx::MachineFileRequest{};

	// When
	const auto prepared = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_TRUE(prepared.has_value()) << prepared.error().message;
	const auto* const file = std::get_if<anpcx::MachineFile>(&prepared->integration);
	ASSERT_NE(file, nullptr);
	EXPECT_TRUE(anpcx::ReadFile(file->path).value_or("").contains("pkg_config_path"));
	EXPECT_TRUE(anpcx::ReadFile(file->path.parent_path() / "pkgconfig/demo.pc").value_or("").contains("Cflags: -I"));
}

#ifndef _WIN32 // the stand-ins are shell scripts
TEST_F(Declared, GivenAPortWithLibrariesWhenAPlainCompilerAsksThenItsModuleIsLinked)
{
	// Given
	auto request = Request();
	request.integration = anpcx::CompilerFlagsRequest{};
	const auto list = request.directory / "deps/vcpkg/x64-test/installed/vcpkg/info/demo_1_x64-test.list";
	File(fs::relative(list, Root()), "x64-test/lib/libdemo.a\n");
	Tool("pkg-config", "case \"$*\" in *--libs*) echo '-L/lib -ldemo' ;; *) echo \"-DNAME=a\\\\ b '-DOTHER=c d'\" ;; esac\n");

	// When
	const auto unnamed = anpcx::VcpkgProvider::Prepare(request);
	request.settings["ports"]["demo"]["modules"] = { "demo" };
	const auto named = anpcx::VcpkgProvider::Prepare(request);

	// Then
	ASSERT_FALSE(unnamed.has_value());
	EXPECT_TRUE(unnamed.error().message.contains("ports.demo.modules")) << unnamed.error().message;
	ASSERT_TRUE(named.has_value()) << named.error().message;
	const auto* const flags = std::get_if<anpcx::CompilerFlags>(&named->integration);
	ASSERT_NE(flags, nullptr);
	EXPECT_TRUE(std::ranges::contains(flags->compile, "-DNAME=a b"));
	EXPECT_TRUE(std::ranges::contains(flags->compile, "-DOTHER=c d"));
	EXPECT_TRUE(std::ranges::contains(flags->link, "-ldemo"));
	EXPECT_TRUE(flags->link.back().starts_with("-Wl,-rpath,"));
}
#endif

TEST_F(Declared, GivenAnInterruptedPairOfBaselineWritesWhenLockedThenRecoversOnlyTheUnfinishedPair)
{
	const std::string before{ R"({"builtin-baseline":"old"})" };
	const std::string after{ R"({"builtin-baseline":"new"})" };
	const std::string config{ R"({"registries":[]})" };
	const auto manifest = File("vcpkg.json", after);
	File("vcpkg-configuration.json", config);
	auto request = Request();
	request.source = anpcx::NativeManifest{ manifest };
	const auto journal = File(
	    ".anpcx/vcpkg-update.json",
	    nlohmann::json{ { "original", before },
	                    { "published", anpcx::Sha256(after) },
	                    { "before", anpcx::Sha256(config) },
	                    { "after", anpcx::Sha256("{}") } }
	        .dump());

	ASSERT_TRUE(anpcx::VcpkgProvider::Lock({ .prepare = request }).has_value());
	EXPECT_EQ(anpcx::ReadFile(manifest), before);
	EXPECT_FALSE(fs::exists(journal));
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Declared, GivenDeclaredOverlayInputsWhenARecipeOrInputChangesThenInstallsAgain)
{
	if (anpcx::CurrentHost() == anpcx::HostOS::Windows)
	{
		GTEST_SKIP() << "requires a pinned Visual Studio environment";
	}
	auto request = Request();
	request.settings["overlay-ports"] = { "overlay" };
	request.settings["overlay-inputs"] = { "env:NOTE", "pin" };
	File("overlay/demo/portfile.cmake", "one");
	File("pin", "1");
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	const auto calls = CallCount();
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	EXPECT_EQ(CallCount(), calls);
	File("overlay/demo/portfile.cmake", "two");
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	File("pin", "2");
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	SetEnvironment("NOTE", "new");
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	EXPECT_EQ(CallCount(), calls + 3);
	request.settings["env"]["VCPKG_OVERLAY_PORTS"] = "elsewhere";
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	ASSERT_TRUE(anpcx::VcpkgProvider::Prepare(request));
	EXPECT_EQ(CallCount(), calls + 5);
}
