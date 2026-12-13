#include <TestSupport.h>

#include <application/BuildService.h>
#include <application/SyncService.h>
#include <composition/Registry.h>
#include <platform/Host.h>

namespace
{
	namespace fs = std::filesystem;

	class Planner : public anpcx::test::SandboxTest
	{
	protected:
		static const anpcx::Components& All()
		{
			return anpcx::DefaultComponents();
		}

		anpcx::Project Here()
		{
			const auto project = anpcx::FindProject(All(), Root());
			EXPECT_TRUE(project.has_value());
			return project.value_or(anpcx::Project{});
		}
	};
}

TEST_F(Planner, GivenAPlanWhenBuiltThenCMakeUsesThePlannedGenerator)
{
	// Given
	CMakeApp();
	const anpcx::BuildOptions options{ .toolOutput = anpcx::OutputRouting::Stderr };
	const auto plan = anpcx::MakePlan(All(), Here(), options);
	ASSERT_TRUE(plan.has_value()) << plan.error().message;

	// When
	const auto built = anpcx::Execute(All(), *plan);

	// Then
	ASSERT_TRUE(built.has_value()) << built.error().message;
	const auto* const planned = std::get_if<anpcx::RegisteredGenerator>(&plan->generator);
	ASSERT_NE(planned, nullptr);
	auto cache = anpcx::ReadFile(built->buildDirectory / "CMakeCache.txt").value_or("");
	std::erase(cache, '\r'); // CMake writes CRLF on Windows
	EXPECT_TRUE(cache.contains("CMAKE_GENERATOR:INTERNAL=" + std::string{ planned->name } + "\n"));
}

TEST_F(Planner, GivenAManifestWithoutACacheWhenPlannedThenNoneIsSelected)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\n[build]\ncache = false\n");

	// When
	const auto plan = anpcx::MakePlan(All(), Here(), {});

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	EXPECT_EQ(plan->cache.entry, nullptr);
	EXPECT_EQ(plan->cache.policy, anpcx::CachePolicy::Disabled);
}

TEST_F(Planner, GivenWhoDecidesTheGeneratorWhenPlannedThenSaysSo)
{
	// Given
	CMakeApp();

	// When
	const auto native = anpcx::MakePlan(All(), Here(), { .components = { .generator = "Xcode" } });
	const auto preset = anpcx::MakePlan(All(), Here(), { .preset = "p" });
	const auto named = anpcx::MakePlan(All(), Here(), { .components = { .generator = "Ninja" } });

	// Then
	ASSERT_TRUE(native.has_value() && preset.has_value() && named.has_value());
	EXPECT_TRUE(std::holds_alternative<anpcx::NativeGenerator>(native->generator));
	EXPECT_TRUE(std::holds_alternative<anpcx::DelegatedGenerator>(preset->generator));
	EXPECT_TRUE(std::holds_alternative<anpcx::RegisteredGenerator>(named->generator));
}

TEST_F(Planner, GivenASingleFileWhenPlannedThenItsLanguageChoosesTheCompiler)
{
	// Given
	const auto compiler = Tool("my-cc", "echo '#define __GNUC__ 14'\n");
	SetEnvironment("CC", compiler.string());

	// When
	const auto plan = anpcx::MakeFilePlan(All(), { .file = File("main.c", "") }, {});

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	EXPECT_EQ(plan->compiler.program, compiler);
}

TEST_F(Planner, GivenAProviderThatCannotServeASingleFileWhenPlannedThenRefuses)
{
	// Given
	const auto file = File("main.cpp", "int main() {}\n");

	// When
	const auto built = anpcx::BuildFile(All(), file, { "fmt" }, { .components = { .provider = "vcpkg" } });

	// Then
	ASSERT_FALSE(built.has_value());
	EXPECT_EQ(built.error().kind, anpcx::ErrorKind::NotImplemented) << built.error().message;
}

TEST_F(Planner, GivenOfflineWhenTheProviderNeedsTheNetworkThenItIsRefusedHoweverItWasChosen)
{
	// Given
	CMakeApp();
	File("vcpkg.json", "{}");
	const anpcx::BuildPolicies offline{ .network = anpcx::NetworkPolicy::Offline };

	// When
	const auto named = anpcx::MakePlan(All(), Here(), { .components = { .provider = "vcpkg" }, .policies = offline });
	const auto detected = anpcx::MakePlan(All(), Here(), { .policies = offline });

	// Then
	ASSERT_FALSE(named.has_value());
	EXPECT_EQ(named.error().kind, anpcx::ErrorKind::NotImplemented);
	ASSERT_FALSE(detected.has_value());
	EXPECT_EQ(detected.error().kind, anpcx::ErrorKind::NotImplemented);
}

TEST_F(Planner, GivenAManifestTheSystemCannotUseWhenPlannedThenItIsOnlyLeftOutOnRequest)
{
	// Given
	File("meson.build", "project('app', 'cpp')\n");
	File("vcpkg.json", "{}");
	const anpcx::ComponentChoice none{ .provider = "none" };

	// When
	const auto detected = anpcx::MakePlan(All(), Here(), {});
	const auto delegated = anpcx::MakePlan(All(), Here(), { .components = none });
	const auto offline =
	    anpcx::MakePlan(All(), Here(), { .components = none, .policies = { .network = anpcx::NetworkPolicy::Offline } });
	const auto file = anpcx::MakeFilePlan(
	    All(), { .file = File("main.cpp", "") }, { .components = none, .policies = { .lock = anpcx::LockPolicy::Locked } });

	// Then
	ASSERT_FALSE(detected.has_value());
	EXPECT_TRUE(detected.error().message.contains("--provider none"));
	ASSERT_TRUE(delegated.has_value()) << delegated.error().message;
	EXPECT_EQ(delegated->provider, nullptr);
	ASSERT_EQ(delegated->notes.size(), 1U);
	EXPECT_FALSE(offline.has_value());
	EXPECT_FALSE(file.has_value());
}

TEST_F(Planner, GivenAConfiguredDirectoryWithoutDependenciesWhenOfflineThenItBuilds)
{
	// Given
	CMakeApp();
	const anpcx::BuildOptions own{ .buildDirectory = Root() / "out", .toolOutput = anpcx::OutputRouting::Stderr };
	ASSERT_TRUE(anpcx::Build(All(), Here(), own).has_value());
	fs::remove(Root() / "out/anpcx-configure.stamp");
	auto offline = own;
	offline.policies.network = anpcx::NetworkPolicy::Offline;

	// When
	const auto built = anpcx::Build(All(), Here(), offline);

	// Then
	EXPECT_TRUE(built.has_value()) << built.error().message;
}

TEST_F(Planner, GivenARequestThatCannotWorkWhenSyncingOrLockingThenNothingIsWritten)
{
	// Given
	CMakeApp();
	File("vcpkg.json", "{}");
	File("conanfile.txt", "");

	// When
	const auto synced = anpcx::SynchronizeProject(
	    All(), Here(), { .components = { .provider = "vcpkg" }, .policies = { .network = anpcx::NetworkPolicy::Offline } });
	const auto locked =
	    anpcx::LockProject(All(), Here(), { .policies = { .lock = anpcx::LockPolicy::Locked } }, anpcx::PinPolicy::Keep);

	// Then
	ASSERT_FALSE(synced.has_value());
	ASSERT_FALSE(locked.has_value());
	EXPECT_EQ(locked.error().kind, anpcx::ErrorKind::Usage);
	EXPECT_FALSE(fs::exists(Root() / ".anpcx"));
}

TEST_F(Planner, GivenAPresetNamingTheProvidersToolchainWhenRejectingThenOnlyOthersFail)
{
	// Given
	const anpcx::ToolchainRequest own =
	    anpcx::ToolchainRequest{ .presets = { { .file = "CMakePresets.json", .references = { "x/conan_toolchain.cmake" } } } };
	const anpcx::ToolchainRequest unreadable =
	    anpcx::ToolchainRequest{ .presets = { { .file = "CMakePresets.json" } } };

	// When
	const auto accepted = anpcx::RejectPresetToolchain(own, "conan_toolchain.cmake", "x");
	const auto refused = anpcx::RejectPresetToolchain(unreadable, "conan_toolchain.cmake", "x");

	// Then
	EXPECT_TRUE(accepted.has_value());
	EXPECT_FALSE(refused.has_value());
}

TEST_F(Planner, GivenAPolicyTheProviderCannotKeepWhenPlannedThenRefuses)
{
	// Given
	CMakeApp();
	File("vcpkg.json", "{}");

	// When
	const auto offline = anpcx::MakePlan(All(), Here(), { .policies = { .network = anpcx::NetworkPolicy::Offline } });
	const auto refreshed = anpcx::MakePlan(All(), Here(), { .policies = { .reuse = anpcx::ReusePolicy::Refresh } });

	// Then
	EXPECT_FALSE(offline.has_value());
	EXPECT_FALSE(refreshed.has_value());
}

TEST_F(Planner, GivenSeveralCandidatesWhenDetectedThenTheOthersAreNamed)
{
	// Given
	CMakeApp();
	File("meson.build", "project('app', 'cpp')\n");
	File("conanfile.txt", "");
	File("vcpkg.json", "{}");

	// When
	const auto plan = anpcx::MakePlan(All(), Here(), {});

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	ASSERT_GE(plan->notes.size(), 2U); // a machine without Conan adds one
	EXPECT_TRUE(plan->notes.front().contains("--system meson"));
	EXPECT_TRUE(plan->notes.at(1).contains("--provider vcpkg"));
}

TEST_F(Planner, GivenAPresetsBuildTypeWhenPreparingThenDependenciesUseIt)
{
	// Given
	CMakeApp();
	File("conanfile.txt", "");
	const auto project = Here();
	const auto& conan = All().providers.front();

	// When
	const auto request = anpcx::MakePrepareRequest(
	    anpcx::ExistingProject{ project }, conan, { .preset = "p" }, { .declaredBuildType = anpcx::BuildType::Debug });

	// Then
	EXPECT_EQ(request.buildType, anpcx::BuildType::Debug);
}

TEST_F(Planner, GivenMissingToolsWhenPlannedThenNothingIsWritten)
{
	// Given
	CMakeApp();
	Hide({ "cmake" });

	// When
	const auto built = anpcx::Build(All(), Here(), {});

	// Then
	ASSERT_FALSE(built.has_value());
	EXPECT_TRUE(built.error().message.contains("cmake not found"));
	EXPECT_FALSE(fs::exists(Root() / ".anpcx"));
}

namespace
{
	class PlannerWithConan : public anpcx::test::ConanSandboxTest
	{
	protected:
		void SetUp() override
		{
			CMakeApp();
			File("conanfile.txt", "[requires]\ndemo/1.0\n");
			File(
			    "CMakePresets.json",
			    R"({"version":3,"configurePresets":[)"
			    R"({"name":"debug","generator":"Ninja","cacheVariables":{"CMAKE_BUILD_TYPE":"Debug"}},)"
			    R"({"name":"custom","generator":"Ninja","cacheVariables":{"CMAKE_BUILD_TYPE":"Profile"}}]})");
		}

		auto Sync(const anpcx::BuildOptions& options)
		{
			const auto& all = anpcx::DefaultComponents();
			return anpcx::SynchronizeProject(all, *anpcx::FindProject(all, Root()), options);
		}
	};
}

TEST_F(PlannerWithConan, GivenAPresetWhenSyncedThenTheDependenciesAreTheOnesABuildPrepares)
{
	// Given
	const anpcx::BuildOptions options{ .preset = "debug", .toolOutput = anpcx::OutputRouting::Stderr };
	const auto& all = anpcx::DefaultComponents();

	// When
	const auto synced = Sync(options);
	const auto built = anpcx::Build(all, *anpcx::FindProject(all, Root()), options);

	// Then
	ASSERT_TRUE(synced.has_value()) << synced.error().message;
	ASSERT_TRUE(built.has_value()) << built.error().message;
	const auto done = synced->value_or(anpcx::Synchronized{});
	EXPECT_EQ(done.buildType, anpcx::BuildType::Debug);
	EXPECT_EQ(CallCount(), 1) << "the build reuses what sync prepared";
}

TEST_F(PlannerWithConan, GivenAPresetWhoseBuildTypeCannotBeMatchedWhenSyncedThenOneMustBeNamed)
{
	// Given
	const anpcx::BuildOptions custom{ .preset = "custom" };
	const anpcx::BuildOptions unknown{ .preset = "missing" };
	const anpcx::BuildOptions named{ .configuration = { .buildType = anpcx::BuildType::Debug }, .preset = "custom" };

	// When
	const auto refused = Sync(custom);
	const auto unread = Sync(unknown);
	const auto accepted = Sync(named);
	const auto& all = anpcx::DefaultComponents();
	fs::remove_all(Root() / ".anpcx");
	const auto built = anpcx::Build(all, *anpcx::FindProject(all, Root()), custom);

	// Then
	ASSERT_FALSE(refused.has_value());
	EXPECT_TRUE(refused.error().message.contains("CMAKE_BUILD_TYPE=Profile"));
	ASSERT_FALSE(unread.has_value());
	EXPECT_TRUE(unread.error().message.contains("cannot be read"));
	EXPECT_TRUE(accepted.has_value()) << accepted.error().message;
	EXPECT_FALSE(built.has_value());
	EXPECT_FALSE(fs::exists(Root() / ".anpcx"));
}

TEST_F(PlannerWithConan, GivenAConfiguredDirectoryWithDependenciesWhenOfflineThenRefuses)
{
	// Given
	const auto& all = anpcx::DefaultComponents();
	const anpcx::BuildOptions own{ .buildDirectory = Root() / "out", .toolOutput = anpcx::OutputRouting::Stderr };
	ASSERT_TRUE(anpcx::Build(all, *anpcx::FindProject(all, Root()), own).has_value());
	fs::remove(Root() / "out/anpcx-configure.stamp");
	auto offline = own;
	offline.policies.network = anpcx::NetworkPolicy::Offline;

	// When
	const auto online = anpcx::Build(all, *anpcx::FindProject(all, Root()), own);
	const auto built = anpcx::Build(all, *anpcx::FindProject(all, Root()), offline);
	const auto synced = Sync({ .components = { .provider = "none" } });

	// Then
	EXPECT_TRUE(online.has_value()) << online.error().message;
	EXPECT_TRUE(synced.has_value()) << synced.error().message;
	ASSERT_FALSE(built.has_value());
	EXPECT_EQ(built.error().kind, anpcx::ErrorKind::NotImplemented);
}

TEST_F(PlannerWithConan, GivenAMultiConfigGeneratorWhenNoTypeIsNamedThenItBuildsTheOneTheDependenciesAreFor)
{
	// Given
	const auto& all = anpcx::DefaultComponents();
	const anpcx::BuildOptions options{ .components = { .generator = "Ninja Multi-Config" },
		                               .toolOutput = anpcx::OutputRouting::Stderr };

	// When
	const auto built = anpcx::Build(all, *anpcx::FindProject(all, Root()), options);

	// Then
	ASSERT_TRUE(built.has_value()) << built.error().message;
	EXPECT_EQ(built->configuration, "Release");
	EXPECT_TRUE(anpcx::ReadFile(Calls()).value_or("").contains("build_type=Release"));
	EXPECT_TRUE(fs::exists(built->buildDirectory / ("Release/app" + std::string{ anpcx::ExecutableSuffix })));
}

TEST_F(PlannerWithConan, GivenABuildTypeAsADefinitionWhenBuiltThenTheDependenciesAreForTheSameOne)
{
	// Given
	const auto& all = anpcx::DefaultComponents();
	const anpcx::BuildOptions options{ .definitions = { "CMAKE_BUILD_TYPE:STRING=debug" }, .toolOutput = anpcx::OutputRouting::Stderr };
	auto overPreset = options;
	overPreset.preset = "custom";

	// When
	const auto built = anpcx::Build(all, *anpcx::FindProject(all, Root()), options);
	const auto withPreset = Sync(overPreset);

	// Then
	ASSERT_TRUE(built.has_value()) << built.error().message;
	EXPECT_EQ(built->buildDirectory.filename(), "Debug");
	ASSERT_TRUE(withPreset.has_value()) << withPreset.error().message;
	EXPECT_EQ(withPreset->value_or(anpcx::Synchronized{}).buildType, anpcx::BuildType::Debug);
	EXPECT_FALSE(anpcx::ReadFile(Calls()).value_or("").contains("build_type=Release"));
}

TEST_F(PlannerWithConan, GivenTwoDifferentBuildTypesWhenPlannedThenItIsAUsageError)
{
	// Given
	const auto& all = anpcx::DefaultComponents();
	const anpcx::BuildOptions options{ .configuration = { .buildType = anpcx::BuildType::Release },
		                               .definitions = { "CMAKE_BUILD_TYPE=Debug" } };
	auto same = options;
	same.definitions = { "CMAKE_BUILD_TYPE=Debug", "CMAKE_BUILD_TYPE=Release" }; // the last one counts, as in CMake
	auto unmanaged = options;
	unmanaged.components.provider = "none";
	const anpcx::BuildOptions unknown{ .definitions = { "CMAKE_BUILD_TYPE=Profile" } };
	const auto project = *anpcx::FindProject(all, Root());

	// When
	const auto refused = anpcx::MakePlan(all, project, options);
	const auto refusedWithoutProvider = anpcx::MakePlan(all, project, unmanaged);
	const auto accepted = anpcx::MakePlan(all, project, same);
	const auto unmatched = anpcx::MakePlan(all, project, unknown);

	// Then
	ASSERT_FALSE(refused.has_value());
	EXPECT_EQ(refused.error().kind, anpcx::ErrorKind::Usage);
	EXPECT_FALSE(refusedWithoutProvider.has_value());
	EXPECT_TRUE(accepted.has_value()) << accepted.error().message;
	ASSERT_FALSE(unmatched.has_value());
	EXPECT_TRUE(unmatched.error().message.contains("CMAKE_BUILD_TYPE=Profile"));
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Planner, GivenSelectionsInTheManifestWhenPlannedThenTheCommandLineWins)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\n[package]\nprovider = \"vcpkg\"\n[build]\ngenerator = \"ninja-multi\"\nconfiguration = \"release\"\n");
	const auto name = [](const anpcx::BuildPlan& plan) { return plan.options.components.generator; };

	// When
	const auto manifest = anpcx::MakePlan(All(), Here(), {});
	const auto asked = anpcx::MakePlan(
	    All(), Here(),
	    { .components = { .provider = "conan", .generator = "Unix Makefiles" },
	      .configuration = { .buildType = anpcx::BuildType::Debug } });
	const auto defined = anpcx::MakePlan(All(), Here(), { .definitions = { "CMAKE_BUILD_TYPE=MinSizeRel" } });
	const auto preset = anpcx::MakePlan(All(), Here(), { .preset = "p" });
	SetEnvironment("CMAKE_GENERATOR", "Ninja");
	const auto environment = anpcx::MakePlan(All(), Here(), {});

	// Then
	ASSERT_TRUE(manifest.has_value()) << manifest.error().message;
	ASSERT_TRUE(asked.has_value() && defined.has_value() && environment.has_value());
	EXPECT_EQ(manifest->provider->descriptor.id.value, "vcpkg");
	EXPECT_EQ(name(*manifest), "Ninja Multi-Config");
	EXPECT_EQ(manifest->options.configuration.buildType, anpcx::BuildType::Release);
	EXPECT_EQ(asked->provider->descriptor.id.value, "conan");
	EXPECT_EQ(name(*asked), "Unix Makefiles");
	EXPECT_EQ(asked->options.configuration.buildType, anpcx::BuildType::Debug);
	EXPECT_EQ(defined->options.configuration.buildType, anpcx::BuildType::MinSizeRel);
	EXPECT_TRUE(!preset || name(*preset).empty());
	EXPECT_TRUE(name(*environment).empty());
}

TEST_F(Planner, GivenATableForAnUnknownProviderWhenPlannedThenIsAnError)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\n[providers.nix]\nflake = \"x\"\n");

	// When
	const auto plan = anpcx::MakePlan(All(), Here(), {});

	// Then
	ASSERT_FALSE(plan.has_value());
	EXPECT_TRUE(plan.error().message.contains("nix"));
}

TEST_F(Planner, GivenTwoProvidersWhenPreparingThenTheyDoNotShareADirectory)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\n");
	const anpcx::GeneratedProject project{ Here() };
	const anpcx::PackageNeeds needs{ .directory = Root() / ".anpcx" };

	// When
	const auto first = anpcx::MakePrepareRequest(project, All().providers[0], {}, needs);
	const auto second = anpcx::MakePrepareRequest(project, All().providers[1], {}, needs);

	// Then
	EXPECT_NE(first.output, second.output);
}
