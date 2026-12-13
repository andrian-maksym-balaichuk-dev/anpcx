#include <cli/Commands.h>

#include <TestSupport.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <application/BuildService.h>

#include <build/systems/cmake/Build.h>

namespace
{
	namespace fs = std::filesystem;

	// Real Meson; skipped where it is not installed.
	class Meson : public anpcx::test::ConanSandboxTest
	{
	protected:
		void SetUp() override
		{
			if (!anpcx::Which("meson") || !anpcx::Which("ninja"))
			{
				GTEST_SKIP() << "meson or ninja is not installed";
			}
		}

		void MesonApp(const std::string& status = "0")
		{
			File("meson.build", "project('m', 'cpp')\nexe = executable('app', 'main.cpp')\ntest('runs', exe)\n");
			File("main.cpp", "int main() { return " + status + "; }\n");
		}

		anpcx::Result<anpcx::BuildResult> Run(const anpcx::BuildOptions& options = { .toolOutput = anpcx::OutputRouting::Stderr })
		{
			const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());
			EXPECT_TRUE(project.has_value());
			return anpcx::Build(anpcx::DefaultComponents(), *project, options);
		}

		static anpcx::Result<int> Execute(const std::vector<std::string>& arguments)
		{
			auto options = anpcx::ParseOptions(arguments);
			EXPECT_TRUE(options.has_value());
			testing::internal::CaptureStdout();
			testing::internal::CaptureStderr();
			auto result = anpcx::RunCommand(*options);
			std::fflush(stdout);
			testing::internal::GetCapturedStdout();
			testing::internal::GetCapturedStderr();
			return result;
		}
	};
}

TEST_F(Meson, GivenAMesonProjectWhenBuiltTwiceThenSetupIsSkippedUntilAnOptionChanges)
{
	// Given
	MesonApp();
	const auto first = Run();

	// When
	const auto second = Run();
	const auto changed = Run({ .definitions = { "warning_level=2" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value()) << second.error().message;
	ASSERT_TRUE(changed.has_value()) << changed.error().message;
	EXPECT_EQ(first->configure, anpcx::ConfigureStatus::Performed);
	EXPECT_EQ(second->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_EQ(changed->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Meson, GivenAMesonProjectWhenRunAndTestedThenUsesItsTargetsAndTests)
{
	// Given
	MesonApp("7");

	// When
	const auto run = Execute({ "run" });
	const auto tested = Execute({ "test", "--release", "--no-cache", "--target", "app", "-j", "2" });

	// Then
	EXPECT_EQ(run.value_or(-1), 7);
	EXPECT_EQ(tested.value_or(-1), 1) << (tested ? "" : tested.error().message);
}

TEST_F(Meson, GivenAConanfileWhenBuiltThenSetupUsesConansMachineFile)
{
	// Given
	MesonApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n");

	// When
	const auto report = Run();

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_EQ(report->dependencies, anpcx::EnvironmentStatus::Installed);
	EXPECT_TRUE(anpcx::ReadFile(Calls()).value_or("").contains("MesonToolchain"));
}

TEST_F(Meson, GivenAUserBuildDirectoryWhenBuiltThenItIsNotWiped)
{
	// Given
	MesonApp();
	const anpcx::BuildOptions options{ .buildDirectory = Root() / "mine", .toolOutput = anpcx::OutputRouting::Stderr };
	ASSERT_TRUE(Run(options).has_value());

	// When
	const auto again = Run(options);
	auto changed = options;
	changed.definitions = { "warning_level=2" };
	const auto reconfigured = Run(changed);

	// Then
	ASSERT_TRUE(again.has_value()) << again.error().message;
	EXPECT_EQ(again->configure, anpcx::ConfigureStatus::Skipped);
	ASSERT_TRUE(reconfigured.has_value()) << reconfigured.error().message;
	EXPECT_EQ(reconfigured->configure, anpcx::ConfigureStatus::Performed);
}

TEST_F(Meson, GivenWhatMesonCannotDoWhenBuiltThenSaysSo)
{
	// Given
	MesonApp();
	File("broken/meson.build", "nonsense(\n");
	File("broken/.git/keep", "");

	// When
	const auto preset = Run({ .preset = "any" });
	const auto generator = Run({ .components = { .generator = "Xcode" } });
	File("vcpkg.json", "{}");
	const auto vcpkg = Run({ .components = { .provider = "vcpkg" } });
	fs::remove(Root() / "vcpkg.json");
	const auto cmake = Run({ .components = { .system = "cmake" } });
	const auto broken = anpcx::Build(
	    anpcx::DefaultComponents(), *anpcx::FindProject(anpcx::DefaultComponents(), Root() / "broken"),
	    { .toolOutput = anpcx::OutputRouting::Stderr });
	File("main.cpp", "int main( {");
	const auto failed = Run({ .toolOutput = anpcx::OutputRouting::Stderr });
	SetEnvironment("PATH", Root().string());
	const auto missing = Run();

	// Then
	EXPECT_FALSE(preset.has_value());
	EXPECT_FALSE(generator.has_value());
	EXPECT_FALSE(vcpkg.has_value());
	EXPECT_FALSE(cmake.has_value());
	EXPECT_FALSE(broken.has_value());
	ASSERT_FALSE(failed.has_value());
	EXPECT_EQ(failed.error().kind, anpcx::ErrorKind::Failed);
	EXPECT_FALSE(missing.has_value());
}

TEST_F(Meson, GivenBothBuildFilesWhenMesonIsChosenThenItBuilds)
{
	// Given
	MesonApp();
	File("CMakeLists.txt", "message(FATAL_ERROR \"cmake must not run\")\n");

	// When
	const auto report = Run({ .components = { .system = "meson" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}

namespace
{
	class MesonBuildTypes : public Meson, public ::testing::WithParamInterface<std::pair<anpcx::BuildType, const char*>>
	{
	protected:
		static bool IsConfiguredAs(const fs::path& directory, const std::string& type)
		{
			std::string output;
			EXPECT_EQ(anpcx::Run({ .arguments = { "meson", "introspect", "--buildoptions", directory.string() }, .capture = &output }), 0);
			std::erase_if(output, [](const char c) { return (c == ' ') || (c == '\n') || (c == '\r'); });
			return output.contains(R"("name":"buildtype","value":")" + type + '"');
		}
	};
}

TEST_P(MesonBuildTypes, GivenABuildTypeWhenBuiltThenMesonAndConanUseTheSameOne)
{
	// Given
	const auto [type, expected] = GetParam();
	MesonApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n");

	// When
	const auto asked = Run({ .configuration = { .buildType = type }, .toolOutput = anpcx::OutputRouting::Stderr });
	const auto defined =
	    Run({ .definitions = { std::string{ "buildtype=" } + expected }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(asked.has_value()) << asked.error().message;
	ASSERT_TRUE(defined.has_value()) << defined.error().message;
	EXPECT_TRUE(IsConfiguredAs(asked->buildDirectory, expected));
	EXPECT_TRUE(IsConfiguredAs(defined->buildDirectory, expected));
	EXPECT_EQ(CallCount(), 1) << "both need the same packages";
	EXPECT_TRUE(anpcx::ReadFile(Calls()).value_or("").contains("build_type=" + std::string{ anpcx::ToString(type) }));
}

INSTANTIATE_TEST_SUITE_P(
    All,
    MesonBuildTypes,
    ::testing::Values(
        std::pair{ anpcx::BuildType::Debug, "debug" },
        std::pair{ anpcx::BuildType::Release, "release" },
        std::pair{ anpcx::BuildType::RelWithDebInfo, "debugoptimized" },
        std::pair{ anpcx::BuildType::MinSizeRel, "minsize" }));

TEST_F(MesonBuildTypes, GivenADirectoryTheUserConfiguredWhenATypeIsAskedForThenItIsApplied)
{
	// Given
	MesonApp();
	File("conanfile.txt", "[requires]\ndemo/1.0\n"); // makes anpcx infer Release, which must not count as asked
	const auto mine = Root() / "mine";
	std::string output;
	ASSERT_EQ(anpcx::Run({ .arguments = { "meson", "setup", "--buildtype=debug", mine.string() }, .capture = &output }), 0);

	// When
	const auto plain = Run({ .buildDirectory = mine, .toolOutput = anpcx::OutputRouting::Stderr });
	const auto isKept = IsConfiguredAs(mine, "debug");
	const anpcx::BuildOptions release{ .configuration = { .buildType = anpcx::BuildType::Release },
		                               .buildDirectory = mine,
		                               .toolOutput = anpcx::OutputRouting::Stderr };
	const auto changed = Run(release);
	const auto again = Run(release);

	// Then
	ASSERT_TRUE(plain.has_value() && changed.has_value() && again.has_value());
	EXPECT_EQ(plain->configure, anpcx::ConfigureStatus::Skipped);
	EXPECT_TRUE(isKept);
	EXPECT_EQ(changed->configure, anpcx::ConfigureStatus::Performed);
	EXPECT_TRUE(IsConfiguredAs(mine, "release"));
	EXPECT_EQ(again->configure, anpcx::ConfigureStatus::Skipped);
}
