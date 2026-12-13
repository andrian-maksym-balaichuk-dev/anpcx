// NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange): any job count is a value of Jobs
#include <config/Manifest.h>
#include <package/providers/conan/Conan.h>

#include <gtest/gtest.h>

#include <string>

namespace
{
	const std::string Base{ "[project]\nname = \"x\"\n\n[dependencies]\n# keep\nfmt = \"*\"\n\n[build]\ncache = "
		                    "true\n" };

	class InvalidManifest : public ::testing::TestWithParam<const char*>
	{};

	class InvalidMetadata : public ::testing::TestWithParam<const char*>
	{};
}

TEST(Manifest, GivenAFullManifestWhenParsedThenReadsEverySetting)
{
	// Given
	const auto* const text = "[project]\nname = \"hi\" # c\nversion = \"2.0\"\nstandard = 20\n[dependencies]\n"
	                         "fmt = \"*\"\n[build]\nbackend = \"auto\"\ncompiler = \"auto\"\njobs = 4\ncache = false\n"
	                         "[toolchain]\nprofile = \"native\"\n";

	// When
	const auto manifest = anpcx::ParseManifest(text);

	// Then
	ASSERT_TRUE(manifest.has_value()) << manifest.error().message;
	EXPECT_EQ(manifest->name, "hi");
	EXPECT_EQ(manifest->version, "2.0");
	EXPECT_EQ(manifest->standard, anpcx::CppStandard::Cpp20);
	EXPECT_EQ(manifest->jobs, anpcx::Jobs{ 4 });
	EXPECT_EQ(manifest->cache, anpcx::CachePolicy::Disabled);
	EXPECT_EQ(manifest->dependencies.at("fmt"), "*");
}

TEST_P(InvalidManifest, GivenInvalidInputWhenParsedThenFails)
{
	// Given
	const auto* const text = GetParam();

	// When
	const auto manifest = anpcx::ParseManifest(text);

	// Then
	EXPECT_FALSE(manifest.has_value()) << text;
}

INSTANTIATE_TEST_SUITE_P(
    Manifest,
    InvalidManifest,
    ::testing::Values(
        "[project]\n",
        "[nope]\n",
        "[project\n",
        "name = \"a\"\n",
        "[project]\nname\n",
        "[project]\nname = \"a b\"\n",
        "[project]\nname = \"a\\\"\n",
        "[project]\nstandard = 15\n",
        "[project]\nunknown = 1\n",
        "[build]\ncompiler = \"gcc\"\n",
        "[build]\njobs = 0\n",
        "[toolchain]\nprofile = \"arm\"\n",
        "[dependencies]\nfmt = 1\n",
        "[project]\nname = 1\n",
        "[project]\nversion = 1\n",
        "[project]\nstandard = x\n",
        "[project]\nname = \"\n",
        "[build]\ncache = yes\n",
        "[build]\ncache = \"true\"\n",
        "[build]\njobs = x\n",
        "[toolchain]\nother = 1\n",
        "[dependencies]\na b = \"1\"\n",
        "[dependencies]\nfmt = \"[1]\"\n",
        "[project]\nname = \"{x}\"\n",
        "project = 1\n",
        "[package]\nprovider = \"a b\"\n",
        "[package]\nmanager = \"conan\"\n",
        "[build]\nconfiguration = \"fast\"\n",
        "[build]\ngenerator = \"\"\n",
        "[project]\nname = \"x\"\n[providers]\nconan = 1\n",
        "[project]\nname = \"x\"\n[providers.conan]\na = 1.5\n",
        "[project]\nname = \"x\"\n[providers.conan]\na = [1979-05-27]\n",
        "[project]\nname = \"x\"\n[providers.conan]\na = \"1\\n2\"\n"));

TEST(Manifest, GivenInjectionAttemptsWhenValidatedThenRejects)
{
	// Given
	const auto* const names = "a\nb";

	// When
	const auto isAccepted = anpcx::IsValidName(names) || anpcx::IsValidName("../x") || anpcx::IsValidName("-x") ||
	    anpcx::IsValidName("") || anpcx::IsValidVersion("1\n[requires]") || anpcx::IsValidVersion("[>=10 <12]");

	// Then
	EXPECT_FALSE(isAccepted);
	EXPECT_TRUE(anpcx::IsValidName("nlohmann_json"));
	EXPECT_TRUE(anpcx::IsValidVersion(">=10 <12"));
}

TEST(Manifest, GivenANewPackageWhenAddedThenKeepsOtherLines)
{
	// Given
	const std::string expected{ "[project]\nname = \"x\"\n\n[dependencies]\n# keep\nfmt = \"*\"\nzlib = "
		                        "\"1.3\"\n\n[build]\ncache = true\n" };

	// When
	const auto text = anpcx::EditDependency(Base, "zlib", "1.3");

	// Then
	EXPECT_EQ(text, expected);
}

TEST(Manifest, GivenAnExistingPackageWhenEditedThenReplacesOrRemovesIt)
{
	// Given
	const std::string name{ "fmt" };

	// When
	const auto replaced = anpcx::EditDependency(Base, name, "12.0.0");
	const auto removed = anpcx::EditDependency(Base, name, std::nullopt);

	// Then
	EXPECT_TRUE(replaced->contains("fmt = \"12.0.0\"\n"));
	EXPECT_FALSE(removed->contains("fmt"));
}

TEST(Manifest, GivenNoDependencySectionWhenAddedThenCreatesIt)
{
	// Given
	const std::string text{ "[project]\nname = \"x\"\n" };

	// When
	const auto edited = anpcx::EditDependency(text, "fmt", "*");

	// Then
	EXPECT_EQ(edited, "[project]\nname = \"x\"\n\n[dependencies]\nfmt = \"*\"\n");
}

TEST(Manifest, GivenAPackageSpecWhenParsedThenSplitsNameAndVersion)
{
	// Given
	const auto* const versioned = "fmt@1.2";

	// When
	const auto package = anpcx::ParsePackageSpec(versioned);

	// Then
	EXPECT_EQ(package->version, "1.2");
	EXPECT_EQ(anpcx::ParsePackageSpec("fmt")->version, "*");
	EXPECT_FALSE(anpcx::ParsePackageSpec("@1").has_value());
}

TEST(Manifest, GivenScriptMetadataWhenParsedThenReadsDependencies)
{
	// Given
	const auto* const source = "// hello\n// /// script\n// [project]\n// standard = 20\n// [dependencies]\n"
	                           "// fmt = \"*\"\n// ///\nint main() {}\n";

	// When
	const auto metadata = anpcx::ParseScriptMetadata(source);

	// Then
	ASSERT_TRUE(metadata.has_value());
	EXPECT_EQ(metadata->standard, anpcx::CppStandard::Cpp20);
	EXPECT_EQ(metadata->dependencies.at("fmt"), "*");
	EXPECT_TRUE(anpcx::ParseScriptMetadata("int main() {}\n")->dependencies.empty());
}

TEST_P(InvalidMetadata, GivenBrokenScriptMetadataWhenParsedThenFails)
{
	// Given
	const auto* const source = GetParam();

	// When
	const auto metadata = anpcx::ParseScriptMetadata(source);

	// Then
	EXPECT_FALSE(metadata.has_value());
}

INSTANTIATE_TEST_SUITE_P(Manifest, InvalidMetadata, ::testing::Values("// /// script\n// [dependencies]\n", "// /// script\nint x;\n// ///\n"));

TEST(Manifest, GivenARangeWhenWrittenAsARequirementThenIsBracketed)
{
	// Given
	const std::string range{ ">=10 <12" };

	// When
	const auto line = anpcx::RequirementLine({ .name = "fmt", .version = range });

	// Then
	EXPECT_EQ(line, "fmt/[>=10 <12]\n");
	EXPECT_EQ(anpcx::RequirementLine({ .name = "fmt", .version = "12.0.0" }), "fmt/12.0.0\n");
}

TEST(Manifest, GivenSelectionsAndProviderTablesWhenParsedThenTheyAreKept)
{
	// Given
	const auto* const text =
	    "[project]\nname = \"x\"\n[package]\nprovider = \"vcpkg\"\n[build]\nsystem = \"cmake\"\n"
	    "generator = \"Unix Makefiles\"\nconfiguration = \"relwithdebinfo\"\ncache = \"auto\"\n"
	    "[providers.vcpkg]\noverlay-ports = ['C:\\ports', \"b\"]\n"
	    "[providers.conan.options]\n\"boost/*:shared\" = false\n[providers.conan.conf]\n\"tools.build:jobs\" = 8\n";

	// When
	const auto manifest = anpcx::ParseManifest(text);

	// Then
	ASSERT_TRUE(manifest.has_value()) << manifest.error().message;
	EXPECT_EQ(manifest->provider, "vcpkg");
	EXPECT_EQ(manifest->system, "cmake");
	EXPECT_EQ(manifest->generator, "Unix Makefiles");
	EXPECT_EQ(manifest->buildType, anpcx::BuildType::RelWithDebInfo);
	EXPECT_EQ(manifest->providers.at("vcpkg").at("overlay-ports"), (std::vector<std::string>{ "C:\\ports", "b" }));
	EXPECT_EQ(manifest->providers.at("conan").at("options.boost/*:shared"), std::vector<std::string>{ "false" });
	EXPECT_EQ(manifest->providers.at("conan").at("conf.tools.build:jobs"), std::vector<std::string>{ "8" });
}

TEST(Manifest, GivenAnErrorWhenParsedThenItsLineIsNamed)
{
	// Given
	const auto* const syntax = "[project]\nname = \"x\"\nversion = \n";
	const auto* const setting = "[project]\nname = \"x\"\n\nunknown = 1\n";

	// When
	const auto syntaxError = anpcx::ParseManifest(syntax);
	const auto settingError = anpcx::ParseManifest(setting);

	// Then
	EXPECT_TRUE(syntaxError.error().message.starts_with("anpcx.toml:3:")) << syntaxError.error().message;
	EXPECT_TRUE(settingError.error().message.starts_with("anpcx.toml:4:")) << settingError.error().message;
}

TEST(Manifest, GivenDependenciesWrittenAnotherWayWhenEditedThenOnlyASafeEditIsMade)
{
	// Given
	const std::string inlined{ "dependencies = { fmt = \"1\" }\n[project]\nname = \"x\"\n" };
	const std::string quoted{ "[project]\nname = \"x\"\n[dependencies]\n\"fmt\" = \"1\"\n" };

	// When
	const auto refused = anpcx::EditDependency(inlined, "zlib", "*");
	const auto replaced = anpcx::EditDependency(quoted, "fmt", "2");

	// Then
	ASSERT_FALSE(refused.has_value());
	EXPECT_TRUE(refused.error().message.contains("by hand"));
	EXPECT_TRUE(replaced->ends_with("[dependencies]\nfmt = \"2\"\n"));
}

TEST(Manifest, GivenAResolutionModeWhenParsedThenOnlyTheKnownWordsAreTaken)
{
	// Given
	const std::string project{ "[project]\nname = \"x\"\n[package]\n" };

	// When
	const auto exact = anpcx::ParseManifest(project + "resolution = \"exact\"\n");
	const auto unknown = anpcx::ParseManifest(project + "resolution = \"lowest\"\n");

	// Then
	ASSERT_TRUE(exact.has_value()) << exact.error().message;
	EXPECT_EQ(exact->resolution, anpcx::ResolutionMode::Exact);
	EXPECT_FALSE(unknown.has_value());
}
// NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)

TEST(Manifest, GivenSourceAndIncludePathsWhenParsingThenTheyAreKept)
{
	// Given
	const auto* const text = "[project]\nname = \"x\"\nsources = [\"main.cpp\", \"lib\"]\ninclude = [\".\"]\n";

	// When
	const auto manifest = anpcx::ParseManifest(text);

	// Then
	ASSERT_TRUE(manifest.has_value()) << manifest.error().message;
	EXPECT_EQ(manifest->sources, (std::vector<std::string>{ "main.cpp", "lib" }));
	EXPECT_EQ(manifest->include, std::vector<std::string>{ "." });
}

TEST(Manifest, GivenAPathThatLeavesTheProjectOrGlobsWhenParsingThenItIsRejected)
{
	for (const auto* const value : { "1", "[1]", "[\"\"]", "[\"/usr\"]", "[\"a/../..\"]", "[\"*.cpp\"]" })
	{
		// Given
		const auto text = std::string{ "[project]\nname = \"x\"\nsources = " } + value + "\n";

		// When
		const auto manifest = anpcx::ParseManifest(text);

		// Then
		EXPECT_FALSE(manifest.has_value()) << value;
	}
}

TEST(Manifest, GivenInvalidTargetsOrOwnershipWhenParsingThenTheyAreRejected)
{
	for (const auto* const body :
	     { "[target.a]\n", "[target.a]\nsources = [\"a.cpp\"]\ntype = \"module\"\n",
	       "[target.a]\nsources = [\"a.cpp\"]\nunknown = []\n", "[target.a]\nsources = [\"a.cpp\"]\ndefines = [1]\n",
	       "[target.a]\nsources = [\"a.cpp\"]\ninclude = [\"..\"]\n", "[target.a]\ntype = \"interface\"\nsources = [\"a.cpp\"]\n",
	       "[target.a]\ntype = \"interface\"\ndefines = [\"X\"]\n", "[target.a]\nsources = [\"a.cpp\"]\naliases = [\"a\"]\n",
	       "[dependencies]\nfmt = \"*\"\n[target.fmt]\nsources = [\"a.cpp\"]\n", "sources = [\"src\"]\n[target.a]\nsources = [\"a.cpp\"]\n",
	       "mode = \"hybrid\"\n", "[package]\ndependencies = \"both\"\n" })
	{
		// Given
		const auto text = std::string{ "[project]\nname = \"x\"\n" } + body;

		// When
		const auto manifest = anpcx::ParseManifest(text);

		// Then
		EXPECT_FALSE(manifest.has_value()) << body;
	}
}

TEST(Manifest, GivenTargetsOrOwnershipInASingleFileWhenParsingThenTheyAreRejected)
{
	// Given
	const auto* const source = "// /// script\n// [project]\n// mode = \"native\"\n// ///\n";

	// When
	const auto manifest = anpcx::ParseScriptMetadata(source);

	// Then
	EXPECT_FALSE(manifest.has_value());
}

TEST(Manifest, GivenAnEnvironmentWhenUsedThenItsSettingsReplaceTheManifests)
{
	// Given
	auto manifest = anpcx::ParseManifest(
	    "[project]\nname = \"a\"\n[build]\nconfiguration = \"release\"\ngenerator = \"ninja\"\n"
	    "[environments.default]\nprovider = \"none\"\n"
	    "[environments.debug]\nconfiguration = \"debug\"\ncompiler = \"clang\"\n");
	ASSERT_TRUE(manifest.has_value());
	auto unnamed = *manifest;

	// When
	const auto named = anpcx::UseEnvironment(*manifest, "debug");
	const auto fallback = anpcx::UseEnvironment(unnamed, "");

	// Then
	ASSERT_TRUE(named.has_value() && fallback.has_value());
	EXPECT_EQ(manifest->buildType, anpcx::BuildType::Debug);
	EXPECT_EQ(manifest->generator, "ninja");
	EXPECT_TRUE(manifest->provider.empty());
	EXPECT_EQ(manifest->environments.at("debug").compiler, "clang");
	EXPECT_EQ(unnamed.provider, "none");
	EXPECT_EQ(unnamed.buildType, anpcx::BuildType::Release);
}

TEST(Manifest, GivenAMissingEnvironmentWhenNamedThenTheOnesThereAreListed)
{
	// Given
	auto manifest = anpcx::ParseManifest("[project]\nname = \"a\"\n[environments.debug]\nconfiguration = \"debug\"\n");
	ASSERT_TRUE(manifest.has_value());

	// When
	const auto missing = anpcx::UseEnvironment(*manifest, "gcc");
	const auto withoutDefault = anpcx::UseEnvironment(*manifest, "");

	// Then
	ASSERT_FALSE(missing.has_value());
	EXPECT_TRUE(missing.error().message.contains("debug"));
	EXPECT_TRUE(withoutDefault.has_value());
}

TEST(Manifest, GivenAnEnvironmentSettingAnpcxCannotKeepWhenParsingThenItIsRejected)
{
	// Given
	const std::string project{ "[project]\nname = \"a\"\n[environments.x]\n" };

	// When
	const auto sanitizers = anpcx::ParseManifest(project + "sanitizers = [\"address\"]\n");
	const auto target = anpcx::ParseManifest(project + "target = \"aarch64-linux-android\"\n");
	const auto script = anpcx::ParseScriptMetadata("// /// script\n// [environments.x]\n// compiler = \"clang\"\n// ///\n");

	// Then
	EXPECT_FALSE(sanitizers.has_value());
	EXPECT_FALSE(target.has_value());
	EXPECT_FALSE(script.has_value());
}
