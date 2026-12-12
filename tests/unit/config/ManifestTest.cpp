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
        "[project]\nname = \"{x}\"\n"));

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
	EXPECT_TRUE(replaced.contains("fmt = \"12.0.0\"\n"));
	EXPECT_FALSE(removed.contains("fmt"));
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
// NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
