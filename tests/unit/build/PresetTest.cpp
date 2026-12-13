#include <TestSupport.h>

#include <build/systems/cmake/Preset.h>

namespace
{
	class Preset : public anpcx::test::SandboxTest
	{
	protected:
		void Presets(const std::string& entries, const std::string& file = "CMakePresets.json")
		{
			File(file, R"({"version":6,"configurePresets":[)" + entries + "]}");
		}
	};

	class PresetBuildType : public Preset, public ::testing::WithParamInterface<anpcx::BuildType>
	{};
}

TEST_P(PresetBuildType, GivenACMakeConfigurationWhenResolvedThenItIsKept)
{
	// Given
	Presets(R"({"name":"p","cacheVariables":{"CMAKE_BUILD_TYPE":")" + std::string{ anpcx::ToString(GetParam()) } + R"("}})");

	// When
	const auto resolved = anpcx::ResolvePreset(Root(), "p");

	// Then
	ASSERT_TRUE(resolved.has_value());
	const auto preset = resolved.value_or(anpcx::ResolvedPreset{});
	EXPECT_EQ(preset.buildType, GetParam());
	EXPECT_TRUE(preset.customBuildType.empty());
}

INSTANTIATE_TEST_SUITE_P(
    Preset,
    PresetBuildType,
    ::testing::Values(anpcx::BuildType::Debug, anpcx::BuildType::Release, anpcx::BuildType::RelWithDebInfo, anpcx::BuildType::MinSizeRel));

TEST_F(Preset, GivenAnIncludedParentWhenResolvedThenItIsRead)
{
	// Given
	Presets(R"({"name":"base","cacheVariables":{"CMAKE_BUILD_TYPE":"Debug"}})", "cmake/base.json");
	File("CMakePresets.json", R"({"version":6,"include":["cmake/base.json","cmake/base.json"],"configurePresets":[{"name":"p","inherits":"base"}]})");

	// When
	const auto resolved = anpcx::ResolvePreset(Root(), "p");

	// Then
	ASSERT_TRUE(resolved.has_value());
	const auto preset = resolved.value_or(anpcx::ResolvedPreset{});
	EXPECT_EQ(preset.buildType, anpcx::BuildType::Debug);
}

TEST_F(Preset, GivenNullAndAToolchainFileWhenResolvedThenTheyOverrideTheParent)
{
	// Given
	Presets(
	    R"({"name":"base","cacheVariables":{"CMAKE_BUILD_TYPE":"Debug","CMAKE_TOOLCHAIN_FILE":"variable.cmake"}},)"
	    R"({"name":"p","inherits":["base"],"toolchainFile":"field.cmake","cacheVariables":{"CMAKE_BUILD_TYPE":null}})");

	// When
	const auto resolved = anpcx::ResolvePreset(Root(), "p");

	// Then
	ASSERT_TRUE(resolved.has_value());
	const auto preset = resolved.value_or(anpcx::ResolvedPreset{});
	EXPECT_EQ(preset.buildType, anpcx::BuildType::Default);
	EXPECT_EQ(preset.toolchain, "field.cmake");
}

TEST_F(Preset, GivenASharedParentOrACycleWhenResolvedThenOnlyTheCycleFails)
{
	// Given
	Presets(
	    R"({"name":"root"},{"name":"a","inherits":"root"},{"name":"b","inherits":"root"},)"
	    R"({"name":"shared","inherits":["a","b"]},{"name":"loop","inherits":"back"},{"name":"back","inherits":"loop"})");

	// When
	const auto shared = anpcx::ResolvePreset(Root(), "shared");
	const auto loop = anpcx::ResolvePreset(Root(), "loop");

	// Then
	EXPECT_TRUE(shared.has_value());
	EXPECT_FALSE(loop.has_value());
}

TEST_F(Preset, GivenMacrosWhenResolvedThenTheyAreExpandedAndUnknownOnesKept)
{
	// Given
	SetEnvironment("ANPCX_TEST_FLAVOUR", "Rel");
	Presets(R"({"name":"base","cacheVariables":{"CMAKE_BUILD_TYPE":"Debug"}})", "cmake/base.json");
	File(
	    "CMakePresets.json",
	    R"({"version":7,"include":["${sourceDir}/cmake/base.json"],"configurePresets":[)"
	    R"({"name":"Release","inherits":"base","environment":{"SUFFIX":"MinSize$penv{ANPCX_TEST_FLAVOUR}"},)"
	    R"("toolchainFile":"${sourceParentDir}/${sourceDirName}/$penv{ANPCX_TEST_FLAVOUR}.cmake${dollar}",)"
	    R"("cacheVariables":{"CMAKE_BUILD_TYPE":"${presetName}"}},)"
	    R"({"name":"own","environment":{"TYPE":"Release"},"cacheVariables":{"CMAKE_BUILD_TYPE":"$env{TYPE}"}},)"
	    R"({"name":"odd","cacheVariables":{"CMAKE_BUILD_TYPE":"${vendor}$x"}}]})");

	// When
	const auto named = anpcx::ResolvePreset(Root(), "Release").value_or(anpcx::ResolvedPreset{});
	const auto own = anpcx::ResolvePreset(Root(), "own").value_or(anpcx::ResolvedPreset{});
	const auto odd = anpcx::ResolvePreset(Root(), "odd").value_or(anpcx::ResolvedPreset{});

	// Then
	EXPECT_EQ(named.buildType, anpcx::BuildType::Release);
	EXPECT_EQ(std::filesystem::path{ named.toolchain.value_or("") }.generic_string(), Root().generic_string() + "/Rel.cmake$");
	EXPECT_EQ(own.buildType, anpcx::BuildType::Release);
	EXPECT_EQ(odd.customBuildType, "${vendor}$x");
}
