#include <TestSupport.h>

#include <application/Planner.h>
#include <application/SupportService.h>
#include <composition/Registry.h>
#include <platform/Host.h>
#include <toolchain/drivers/gnu/GnuDriver.h>
#include <toolchain/drivers/msvc/MsvcDriver.h>

namespace
{
	struct Identity
	{
		anpcx::CompilerDriver driver;
		const char* macros;
		const char* expected;
	};

	class Identification : public ::testing::TestWithParam<Identity>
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
	const auto [driver, macros, expected] = GetParam();

	// When
	std::string claimed;
	for (const auto& compiler : anpcx::DefaultComponents().compilers)
	{
		if ((compiler.driver == driver) && compiler.identifies(macros))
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
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 4\n#define __clang__ 1\n#define __apple_build_version__ 1700\n", "appleclang" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 4\n#define __clang__ 1\n", "clang" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 4\n#define __clang__ 1\n#define __EMSCRIPTEN__ 1\n", "emscripten" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 4\n#define __clang__ 1\n#define __INTEL_LLVM_COMPILER 20250000\n", "icpx" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 4\n#define __clang__ 1\n#define __ANDROID__ 1\n", "androidndk" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __NVCC__ 1\n", "nvcc" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 14\n#define __MINGW32__ 1\n", "gcc" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define __GNUC__ 14\n", "gcc" },
        Identity{ anpcx::CompilerDriver::Gnu, "#define _MSC_VER 1940\n", "" },
        Identity{ anpcx::CompilerDriver::Cl, "#define _MSC_VER 1940\n", "msvc" },
        Identity{ anpcx::CompilerDriver::Cl, "#define _MSC_VER 1940\n#define __clang__ 1\n", "clang-cl" }));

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
	const std::vector<const char*> names{ "g++",  "c++",      "clang++",
		                                  "cl",   "clang-cl", "em++",
		                                  "icpx", "nvcc",     "aarch64-linux-android21-clang++" };
	Hide({ names.begin(), names.end() });
	const auto absent = anpcx::DescribeSupport(all);
	for (const auto* const name : names)
	{
		// nvcc is known by its version, not by macros: a script that prints macros is no nvcc, so there is none.
		if (std::string_view{ name } == "nvcc")
		{
			continue;
		}
		Tool(name, "echo '#define __GNUC__ 14'\n");
	}

	// When
	const auto present = anpcx::DescribeSupport(all);

	// Then
	for (std::size_t i{ 0 }; i < all.compilers.size(); ++i)
	{
		const auto isGcc = all.compilers[i].descriptor.id.value == "gcc";
		EXPECT_EQ(absent.compilers[i].availability, anpcx::Availability::Missing);
		const auto isNvcc = all.compilers[i].descriptor.id.value == "nvcc";
		EXPECT_EQ(
		    present.compilers[i].availability,
		    isGcc ? anpcx::Availability::Available : (isNvcc ? anpcx::Availability::Missing : anpcx::Availability::Incompatible));
	}
}

TEST_F(Compilers, GivenACompilerThatOnlyPreprocessesWhenPlannedThenItIsMsvc)
{
	// Given
	SetEnvironment("CXX", Tool("fake-cl", "[ \"$1\" = -dM ] && exit 2\necho 'anpcx_msvc 1940'\n").string());

	// When
	const auto plan = Plan();

	// Then
	ASSERT_TRUE(plan.has_value()) << plan.error().message;
	EXPECT_EQ(plan->compiler.entry->descriptor.id.value, "msvc");
}

TEST_F(Compilers, GivenNoDefaultNameWhenPlannedThenARegisteredCompilerIsFound)
{
	// Given
	SetEnvironment("CC", std::nullopt);
	SetEnvironment("CXX", std::nullopt);
	Hide(
	    { "cc", "c++", "gcc", "g++", "clang", "clang++", "cl", "clang-cl", "em++", "emcc", "icpx", "icx", "nvcc",
	      "aarch64-linux-android21-clang++", "aarch64-linux-android21-clang" });
	const auto none = Plan();
	const auto file = File("main.c", "");
	const auto isWindows = anpcx::CurrentHost() == anpcx::HostOS::Windows;
	const auto clangCl = Tool("clang-cl", "echo 'anpcx_msvc 1940'\necho 'anpcx_clang 1'\n");
	const auto gcc = Tool("gcc", "echo '#define __GNUC__ 14'\n");
	const auto gxx = Tool("g++", "echo '#define __GNUC__ 14'\n");

	// When
	const auto found = Plan();
	const auto foundForC = anpcx::MakeFilePlan(anpcx::DefaultComponents(), { .file = file }, {});
	SetEnvironment("CXX", "anpcx-no-such-compiler");
	const auto named = Plan();

	// Then
	ASSERT_FALSE(none.has_value());
	EXPECT_TRUE(none.error().message.contains("not found"));
	ASSERT_TRUE(found.has_value()) << found.error().message;
	EXPECT_EQ(found->compiler.program, isWindows ? clangCl : gxx) << "clang-cl links on Windows only";
	ASSERT_TRUE(foundForC.has_value()) << foundForC.error().message;
	EXPECT_EQ(foundForC->compiler.program, isWindows ? clangCl : gcc);
	EXPECT_FALSE(named.has_value()) << "a compiler the user named is never replaced";
}

TEST(ClDriver, GivenGnuSpelledFlagsWhenTheCommandsAreMadeThenTheyAreTranslated)
{
	// Given
	const anpcx::CompileRequest request{ .compiler = "cl",
		                                 .source = "a.cpp",
		                                 .output = "a.exe",
		                                 .buildType = anpcx::BuildType::Debug,
		                                 .compileFlags = { "-isystem", "inc", "-DX=1" },
		                                 .linkFlags = { "-Llib", "-l", "fmt", "-Wl,-rpath,lib" } };

	// When
	std::string compile;
	for (const auto& argument : anpcx::ClCommand(request)) { compile += argument + " "; }
	std::string link;
	for (const auto& argument : anpcx::ClLink(request)) { link += argument + " "; }

	// Then
	EXPECT_EQ(compile, "cl -nologo -std:c++latest -EHsc -Zc:__cplusplus -MDd -Od -Z7 -I inc -DX=1 -c a.cpp -Foa.exe ");
	EXPECT_TRUE(link.ends_with("-link -INCREMENTAL:NO -PDBALTPATH:%_PDB% -LIBPATH:lib fmt.lib ")) << link;
}

TEST(ClDriver, GivenADependencyReportWhenReadThenListsTheSourceAndItsHeaders)
{
	// Given
	const auto* const report = R"({"Version":"1.2","Data":{"Source":"a.cpp","Includes":["a.h","b.h"]}})";

	// When
	const auto files = anpcx::ParseSourceDependencies(report);

	// Then
	EXPECT_EQ(files, (std::vector<std::string>{ "a.cpp", "a.h", "b.h" }));
	EXPECT_TRUE(anpcx::ParseSourceDependencies("not json").empty());
	EXPECT_TRUE(anpcx::ParseSourceDependencies(R"({"Data":1})").empty());
}

TEST(ClDriver, GivenPrintedIncludesWhenReadThenListsTheHeadersOnly)
{
	// Given
	const auto* const output = "a.cpp\r\nNote: including file: C:/my inc/a.h\r\nNote: including file:  b.h\r\n";

	// When
	const auto files = anpcx::ParseShowIncludes(output);

	// Then
	EXPECT_EQ(files, (std::vector<std::string>{ "C:/my inc/a.h", "b.h" }));
}

TEST(NvccDriver, GivenALinkWithATraceWhenMadeThenTheLinkerOptionGoesThroughXlinker)
{
	// When
	const auto command = anpcx::NvccLink({ .compiler = "nvcc", .source = "a.o", .output = "a", .dependencyFile = "a.d" });

	// Then
	std::string text;
	for (const auto& argument : command) { text += argument + " "; }
	EXPECT_TRUE(text.contains("-Xlinker -t")) << text;
	EXPECT_FALSE(text.contains("-Wl,")) << text;
}
