#include <TestSupport.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <application/BuildService.h>

#include <build/systems/cmake/Build.h>

namespace
{
	class FileApi : public anpcx::test::SandboxTest
	{
	protected:
		std::filesystem::path Built(const std::string& extra)
		{
			CMakeApp("x", extra);
			const auto report = anpcx::Build(
			    anpcx::DefaultComponents(), *anpcx::FindProject(anpcx::DefaultComponents(), Root()),
			    { .toolOutput = anpcx::OutputRouting::Stderr });
			EXPECT_TRUE(report.has_value());
			return report->buildDirectory;
		}
	};
}

TEST_F(FileApi, GivenOneExecutableWhenFoundThenNeedsNoName)
{
	// Given
	const auto build = Built("");

	// When
	const auto program = anpcx::FindExecutable(build, "");

	// Then
	ASSERT_TRUE(program.has_value());
	EXPECT_EQ(program->filename(), "app");
	EXPECT_FALSE(anpcx::FindExecutable(build, "other").has_value());
}

TEST_F(FileApi, GivenTwoExecutablesWhenFoundThenANameIsRequired)
{
	// Given
	const auto build = Built("add_executable(second main.cpp)\n");

	// When
	const auto unnamed = anpcx::FindExecutable(build, "");

	// Then
	ASSERT_FALSE(unnamed.has_value());
	EXPECT_TRUE(unnamed.error().message.contains("second"));
	EXPECT_TRUE(anpcx::FindExecutable(build, "second").has_value());
}

TEST_F(FileApi, GivenNoReplyWhenFoundThenFails)
{
	// Given
	const auto build = Root() / "never-configured";

	// When
	const auto program = anpcx::FindExecutable(build, "");

	// Then
	EXPECT_FALSE(program.has_value());
}

TEST_F(FileApi, GivenAnotherToolsQueryWhenFoundThenItIsIgnored)
{
	// Given
	File(".anpcx/build/default/.cmake/api/v1/query/cache-v2", "");
	const auto build = Built("");

	// When
	const auto program = anpcx::FindExecutable(build, "");

	// Then
	EXPECT_TRUE(program.has_value());
}
