#include <TestSupport.h>

#include <application/Planner.h>
#include <application/SupportService.h>
#include <composition/Registry.h>
#include <toolchain/drivers/gnu/GnuDriver.h>

namespace
{
	class Identification : public ::testing::TestWithParam<std::pair<const char*, const char*>>
	{};

	class BuildTypeFlags : public ::testing::TestWithParam<std::pair<anpcx::BuildType, const char*>>
	{};

	class Compilers : public anpcx::test::SandboxTest
	{
	protected:
		// A compiler that predefines `macros` and records every call.
		void FakeCompiler(const std::string& macros)
		{
			SetEnvironment("CXX", Tool("fake-c++", "echo x >> \"" + Calls().string() + "\"\necho '" + macros + "'\n").string());
		}

		[[nodiscard]] std::filesystem::path Calls() const
		{
			return Root() / "calls";
		}

		auto Plan()
		{
			return anpcx::MakeFilePlan(anpcx::DefaultComponents(), { .file = File("main.cpp", "") }, {});
		}
	};
}

TEST_P(Identification, GivenItsMacrosWhenIdentifiedThenOnlyOneCompilerClaimsThem)
{
	// Given
	const auto [macros, expected] = GetParam();

	// When
	std::string claimed;
	for (const auto& compiler : anpcx::DefaultComponents().compilers)
	{
		if (compiler.identifies(macros))
		{
			claimed += compiler.descriptor.id.value;
		}
	}

	// Then
	EXPECT_EQ(claimed, expected);
}

INSTANTIATE_TEST_SUITE_P(
    Compilers,
    Identification,
    ::testing::Values(
        std::pair{ "#define __GNUC__ 4\n#define __clang__ 1\n#define __apple_build_version__ 1700\n", "appleclang" },
        std::pair{ "#define __GNUC__ 4\n#define __clang__ 1\n", "clang" },
        std::pair{ "#define __GNUC__ 14\n", "gcc" },
        std::pair{ "#define _MSC_VER 1940\n", "" }));

TEST_P(BuildTypeFlags, GivenABuildTypeWhenTheCommandIsMadeThenItHasCMakesFlags)
{
	// Given
	const auto [type, expected] = GetParam();

	// When
	const auto command =
	    anpcx::GnuCompile({ .compiler = "cc", .source = "a.c", .language = anpcx::Language::C, .buildType = type });

	// Then
	std::string text;
	for (const auto& argument : command) { text += argument + " "; }
	EXPECT_EQ(text, std::string{ "cc -std=c17 " } + expected + " -c a.c ");
}

INSTANTIATE_TEST_SUITE_P(
    Gnu,
    BuildTypeFlags,
    ::testing::Values(
        std::pair{ anpcx::BuildType::Default, "-g" },
        std::pair{ anpcx::BuildType::Debug, "-g" },
        std::pair{ anpcx::BuildType::Release, "-O3 -DNDEBUG" },
        std::pair{ anpcx::BuildType::RelWithDebInfo, "-O2 -g -DNDEBUG" },
        std::pair{ anpcx::BuildType::MinSizeRel, "-Os -DNDEBUG" }));

TEST_F(Compilers, GivenAKnownCompilerWhenPlannedAgainThenItIsNotAskedAgain)
{
	// Given
	FakeCompiler("#define __GNUC__ 14");
	const auto first = Plan();

	// When
	const auto second = Plan();

	// Then
	ASSERT_TRUE(first.has_value() && second.has_value());
	ASSERT_NE(second->compiler.entry, nullptr);
	EXPECT_EQ(second->compiler.entry->descriptor.id.value, "gcc");
	EXPECT_EQ(anpcx::ReadFile(Calls()), "x\n");
}

TEST_F(Compilers, GivenAnUnknownOrBrokenCompilerWhenPlannedThenSaysSo)
{
	// Given
	FakeCompiler("#define __TINYC__ 1");
	const auto unknown = Plan();
	SetEnvironment("CXX", Tool("broken-c++", "exit 1\n").string());

	// When
	const auto broken = Plan();

	// Then
	ASSERT_FALSE(unknown.has_value());
	EXPECT_TRUE(unknown.error().message.contains("set CC or CXX"));
	EXPECT_FALSE(broken.has_value());
}

TEST_F(Compilers, GivenWhatTheCompilerNamesAreWhenDescribedThenSupportSaysSo)
{
	// Given
	const auto& all = anpcx::DefaultComponents();
	Hide({ "g++", "c++", "clang++" });
	const auto absent = anpcx::DescribeSupport(all);
	for (const auto* const name : { "g++", "c++", "clang++" }) { Tool(name, "echo '#define __GNUC__ 14'\n"); }

	// When
	const auto present = anpcx::DescribeSupport(all);

	// Then
	for (std::size_t i{ 0 }; i < all.compilers.size(); ++i)
	{
		const auto isGcc = all.compilers[i].descriptor.id.value == "gcc";
		EXPECT_EQ(absent.compilers[i].availability, anpcx::Availability::Missing);
		EXPECT_EQ(present.compilers[i].availability, isGcc ? anpcx::Availability::Available : anpcx::Availability::Incompatible);
	}
}
