#include <cx/core/Manifest.h>

#include <gtest/gtest.h>

#include <string>

namespace
{
	const std::string Base{ "[project]\nname = \"x\"\n\n[dependencies]\n# keep\nfmt = \"*\"\n\n[build]\ncache = "
		                    "true\n" };
}

TEST(Manifest, GivenAFullManifestWhenParsedThenReadsEverySetting)
{
	const auto manifest = Cx::ParseManifest(
	    "[project]\nname = \"hi\" # c\nstandard = 20\n[dependencies]\nfmt = \"*\"\n"
	    "[build]\nbackend = \"auto\"\njobs = 4\ncache = false\n");

	ASSERT_TRUE(manifest.has_value());
	EXPECT_EQ(manifest->name, "hi");
	EXPECT_EQ(manifest->standard, 20);
	EXPECT_EQ(manifest->jobs, 4);
	EXPECT_FALSE(manifest->cache);
	EXPECT_EQ(manifest->dependencies.at("fmt"), "*");
}

TEST(Manifest, GivenInvalidInputWhenParsedThenFails)
{
	for (const auto* const text : { "[project]\n", "[project]\nname = \"a b\"\n", "[project]\nname = \"a\"\nstandard = 15\n",
	                                "[project]\nname = \"a\"\n[build]\ncompiler = \"gcc\"\n",
	                                "[project]\nname = \"a\"\n[dependencies]\nfmt = 1\n", "[nope]\n", "name = \"a\"\n" })
	{
		EXPECT_FALSE(Cx::ParseManifest(text).has_value()) << text;
	}
}

TEST(Manifest, GivenInjectionAttemptsWhenValidatedThenRejects)
{
	EXPECT_FALSE(Cx::IsValidName("a\nb"));
	EXPECT_FALSE(Cx::IsValidName("../x"));
	EXPECT_FALSE(Cx::IsValidName("-x"));
	EXPECT_FALSE(Cx::IsValidVersion("1\n[requires]"));
	EXPECT_FALSE(Cx::IsValidVersion("[>=10 <12]"));
	EXPECT_TRUE(Cx::IsValidName("nlohmann_json"));
	EXPECT_TRUE(Cx::IsValidVersion(">=10 <12"));
}

TEST(Manifest, GivenANewPackageWhenAddedThenKeepsOtherLines)
{
	EXPECT_EQ(Cx::EditDependency(Base, "zlib", "1.3"), "[project]\nname = \"x\"\n\n[dependencies]\n# keep\nfmt = \"*\"\nzlib = \"1.3\"\n\n[build]\ncache = true\n");
}

TEST(Manifest, GivenAnExistingPackageWhenEditedThenReplacesOrRemovesIt)
{
	EXPECT_TRUE(Cx::EditDependency(Base, "fmt", "12.0.0").contains("fmt = \"12.0.0\"\n"));
	EXPECT_FALSE(Cx::EditDependency(Base, "fmt", std::nullopt).contains("fmt"));
}

TEST(Manifest, GivenNoDependencySectionWhenAddedThenCreatesIt)
{
	EXPECT_EQ(Cx::EditDependency("[project]\nname = \"x\"\n", "fmt", "*"), "[project]\nname = \"x\"\n\n[dependencies]\nfmt = \"*\"\n");
}

TEST(Manifest, GivenAPackageSpecWhenParsedThenSplitsNameAndVersion)
{
	EXPECT_EQ(Cx::ParsePackageSpec("fmt@1.2")->version, "1.2");
	EXPECT_EQ(Cx::ParsePackageSpec("fmt")->version, "*");
	EXPECT_FALSE(Cx::ParsePackageSpec("@1").has_value());
}
