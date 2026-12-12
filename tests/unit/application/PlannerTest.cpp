#include <TestSupport.h>

#include <application/BuildService.h>
#include <application/SyncService.h>
#include <composition/Registry.h>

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
	const auto built = anpcx::Execute(All(), *plan, options);

	// Then
	ASSERT_TRUE(built.has_value()) << built.error().message;
	const auto* const planned = std::get_if<anpcx::RegisteredGenerator>(&plan->generator);
	ASSERT_NE(planned, nullptr);
	const auto cache = anpcx::ReadFile(built->buildDirectory / "CMakeCache.txt").value_or("");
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
	const auto compiler = Tool("my-cc", "true\n");
	SetEnvironment("CC", compiler.string());

	// When
	const auto plan = anpcx::MakeFilePlan(All(), { .file = File("main.c", "") }, {});

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	EXPECT_EQ(plan->compiler, compiler);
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

TEST_F(Planner, GivenOfflineWhenTheProviderNeedsTheNetworkThenItIsRefusedOrNoted)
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
	ASSERT_TRUE(detected.has_value());
	EXPECT_EQ(detected->notes.size(), 1U);
}

TEST_F(Planner, GivenAManifestTheSystemCannotUseWhenDetectedThenItIsLeftOutAndSaidSo)
{
	// Given
	File("meson.build", "project('app', 'cpp')\n");
	File("vcpkg.json", "{}");

	// When
	const auto plan = anpcx::MakePlan(All(), Here(), {});

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	EXPECT_EQ(plan->provider, nullptr);
	ASSERT_EQ(plan->notes.size(), 1U);
	EXPECT_TRUE(plan->notes.front().contains("vcpkg.json is ignored"));
}

TEST_F(Planner, GivenARequestThatCannotWorkWhenSyncingOrLockingThenNothingIsWritten)
{
	// Given
	CMakeApp();
	File("vcpkg.json", "{}");
	File("conanfile.txt", "");

	// When
	const auto synced = anpcx::SynchronizeProject(All(), Here(), { .components = { .provider = "vcpkg" } });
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
	const anpcx::IntegrationRequest own =
	    anpcx::ToolchainRequest{ .presets = { { .file = "CMakePresets.json", .references = { "x/conan_toolchain.cmake" } } } };
	const anpcx::IntegrationRequest unreadable =
	    anpcx::ToolchainRequest{ .presets = { { .file = "CMakePresets.json" } } };

	// When
	const auto accepted = anpcx::RejectPresetToolchain(own, "conan_toolchain.cmake", "x");
	const auto refused = anpcx::RejectPresetToolchain(unreadable, "conan_toolchain.cmake", "x");

	// Then
	EXPECT_TRUE(accepted.has_value());
	EXPECT_FALSE(refused.has_value());
}
