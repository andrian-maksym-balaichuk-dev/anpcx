#include <cli/Commands.h>

#include <TestSupport.h>

#include <build/backends/cmake/Build.h>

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

		anpcx::Result<anpcx::Report> Run(const anpcx::BuildOptions& options = { .isLoggingToStderr = true })
		{
			const auto project = anpcx::FindProject(Root());
			EXPECT_TRUE(project.has_value());
			return anpcx::Build(*project, options);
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
	const auto changed = Run({ .definitions = { "warning_level=2" }, .isLoggingToStderr = true });

	// Then
	ASSERT_TRUE(first.has_value()) << first.error().message;
	ASSERT_TRUE(second.has_value()) << second.error().message;
	ASSERT_TRUE(changed.has_value()) << changed.error().message;
	EXPECT_TRUE(first->isConfigured);
	EXPECT_FALSE(second->isConfigured);
	EXPECT_TRUE(changed->isConfigured);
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
	EXPECT_EQ(tested.value_or(-1), 1);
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
	EXPECT_TRUE(report->hasInstalledDependencies);
	EXPECT_TRUE(anpcx::ReadFile(Calls()).value_or("").contains("MesonToolchain"));
}

TEST_F(Meson, GivenAUserBuildDirectoryWhenBuiltThenItIsNotWiped)
{
	// Given
	MesonApp();
	const anpcx::BuildOptions options{ .buildDirectory = Root() / "mine", .isLoggingToStderr = true };
	ASSERT_TRUE(Run(options).has_value());

	// When
	const auto again = Run(options);
	auto changed = options;
	changed.definitions = { "warning_level=2" };
	const auto reconfigured = Run(changed);

	// Then
	ASSERT_TRUE(again.has_value()) << again.error().message;
	EXPECT_FALSE(again->isConfigured);
	ASSERT_TRUE(reconfigured.has_value()) << reconfigured.error().message;
	EXPECT_TRUE(reconfigured->isConfigured);
}

TEST_F(Meson, GivenWhatMesonCannotDoWhenBuiltThenSaysSo)
{
	// Given
	MesonApp();
	File("vcpkg.json", "{}");
	File("broken/meson.build", "nonsense(\n");
	File("broken/.git/keep", "");

	// When
	const auto preset = Run({ .preset = "any" });
	const auto generator = Run({ .generator = "Xcode" });
	const auto vcpkg = Run({ .provider = "vcpkg" });
	const auto cmake = Run({ .system = "cmake" });
	const auto broken = anpcx::Build(*anpcx::FindProject(Root() / "broken"), { .isLoggingToStderr = true });
	File("main.cpp", "int main( {");
	const auto failed = Run({ .isLoggingToStderr = true });
	SetEnvironment("PATH", Root().string());
	const auto missing = Run();

	// Then
	EXPECT_FALSE(preset.has_value());
	EXPECT_FALSE(generator.has_value());
	EXPECT_FALSE(vcpkg.has_value());
	EXPECT_FALSE(cmake.has_value());
	EXPECT_FALSE(broken.has_value());
	EXPECT_FALSE(failed.has_value());
	EXPECT_FALSE(missing.has_value());
}

TEST_F(Meson, GivenBothBuildFilesWhenMesonIsChosenThenItBuilds)
{
	// Given
	MesonApp();
	File("CMakeLists.txt", "message(FATAL_ERROR \"cmake must not run\")\n");

	// When
	const auto report = Run({ .system = "meson", .isLoggingToStderr = true });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}
