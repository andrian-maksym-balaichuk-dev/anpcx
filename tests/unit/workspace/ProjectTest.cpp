#include <TestSupport.h>

#include <application/SyncService.h>
#include <build/systems/cmake/Project.h>

#include <application/InspectService.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <workspace/Project.h>

#include <nlohmann/json.hpp>

namespace
{
	namespace fs = std::filesystem;

	class Project : public anpcx::test::SandboxTest
	{
	protected:
		void Manifest(const std::string& dependencies = "")
		{
			File("anpcx.toml", "[project]\nname = \"demo\"\n[dependencies]\n" + dependencies);
		}
	};
}

TEST_F(Project, GivenANestedCMakeRepositoryWhenFoundFromInsideThenReturnsTheOutermostProject)
{
	// Given
	fs::create_directories(Root() / ".git");
	CMakeApp();
	File("lib/deep/CMakeLists.txt", "");

	// When
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root() / "lib/deep");

	// Then
	ASSERT_TRUE(project.has_value());
	EXPECT_EQ(project->root, Root());
	EXPECT_EQ(project->state, Root() / ".anpcx");
	EXPECT_FALSE(project->IsGenerated());
}

TEST_F(Project, GivenNoRepositoryWhenFoundThenNeverClimbs)
{
	// Given
	CMakeApp();
	File("sub/file", "");

	// When
	const auto below = anpcx::FindProject(anpcx::DefaultComponents(), Root() / "sub");

	// Then
	EXPECT_FALSE(below.has_value());
	EXPECT_TRUE(anpcx::FindProject(anpcx::DefaultComponents(), Root()).has_value());
	EXPECT_FALSE(anpcx::FindProject(anpcx::DefaultComponents(), "/").has_value());
}

TEST_F(Project, GivenAManifestWhenFoundThenItIsGeneratedOrRejected)
{
	// Given
	Manifest();

	// When
	const auto generated = anpcx::FindProject(anpcx::DefaultComponents(), Root());
	File("anpcx.toml", "[broken\n");
	const auto broken = anpcx::FindProject(anpcx::DefaultComponents(), Root());

	// Then
	ASSERT_TRUE(generated.has_value());
	EXPECT_TRUE(generated->IsGenerated());
	EXPECT_FALSE(broken.has_value());
}

TEST_F(Project, GivenAReadOnlyTreeWhenFoundThenKeepsStateInTheCache)
{
	// Given
	if (anpcx::test::IgnoresPermissions())
	{
		GTEST_SKIP() << "root ignores file permissions";
	}
	fs::create_directories(Root() / "ro");
	File("ro/CMakeLists.txt", "project(x)");
	fs::permissions(Root() / "ro", fs::perms::owner_read | fs::perms::owner_exec);

	// When
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root() / "ro");

	// Then
	ASSERT_TRUE(project.has_value());
	EXPECT_TRUE(project->state.string().starts_with((Root() / "cache").string()));
}

TEST_F(Project, GivenAnUnusableStateDirectoryWhenPreparedThenFails)
{
	// Given
	File("state", "a file");

	// When
	const auto prepared = anpcx::PrepareState({ .state = Root() / "state/inside" });

	// Then
	EXPECT_FALSE(prepared.has_value());
}

TEST_F(Project, GivenARichRepositoryWhenInspectedThenDescribesIt)
{
	// Given
	CMakeApp();
	File("vcpkg.json", "{}");
	File("MODULE.bazel", "");
	File(".gitmodules", "");
	File("out/CMakeCache.txt", "");
	File("CMakePresets.json", R"({"configurePresets":[{"name":"a"},{"name":"b","hidden":true}]})");
	File("CMakeUserPresets.json", "{ not json");

	// When
	const auto report = nlohmann::json::parse(anpcx::InspectJson(anpcx::DefaultComponents(), Root()));

	// Then
	EXPECT_EQ(report["kind"], "cmake");
	EXPECT_EQ(report["confidence"], "high");
	EXPECT_EQ(report["presets"], nlohmann::json::array({ "a" }));
	EXPECT_EQ(report["buildDirectories"], nlohmann::json::array({ "out" }));
	EXPECT_EQ(report["packageManifests"], nlohmann::json::array({ "vcpkg.json" }));
	EXPECT_EQ(report["unsupportedBuildSystems"], nlohmann::json::array({ "MODULE.bazel" }));
	EXPECT_TRUE(report["gitSubmodules"]);
	EXPECT_EQ(report["notes"].size(), 2U);
}

TEST_F(Project, GivenFragmentsManifestsOrNothingWhenInspectedThenReportsConfidence)
{
	// Given
	File("fragment/CMakeLists.txt", "add_library(x x.c)");
	File("own/anpcx.toml", "[project]\nname = \"demo\"\n");
	fs::create_directories(Root() / "empty");

	// When
	const auto fragment = nlohmann::json::parse(anpcx::InspectJson(anpcx::DefaultComponents(), Root() / "fragment"));
	const auto own = nlohmann::json::parse(anpcx::InspectJson(anpcx::DefaultComponents(), Root() / "own"));
	const auto empty = nlohmann::json::parse(anpcx::InspectJson(anpcx::DefaultComponents(), Root() / "empty"));

	// Then
	EXPECT_EQ(fragment["confidence"], "low");
	EXPECT_EQ(own["kind"], "anpcx");
	EXPECT_EQ(empty["kind"], "unknown");
}

TEST_F(Project, GivenDifferentProjectsWhenNamingTheConfigurationThenDependsOnItsKind)
{
	// Given
	Manifest();
	const auto generated = anpcx::FindProject(anpcx::DefaultComponents(), Root());

	// When
	const auto chosen = anpcx::ResolveBuildType(*generated, nullptr, anpcx::BuildType::Release);
	const auto implicit = anpcx::ResolveBuildType(*generated, nullptr, anpcx::BuildType::Default);

	// Then
	EXPECT_EQ(chosen, anpcx::BuildType::Release);
	EXPECT_EQ(implicit, anpcx::BuildType::Debug);
	EXPECT_EQ(
	    anpcx::ResolveBuildType(
	        { .root = Root(), .markers = { "CMakeLists.txt" } }, &anpcx::DefaultComponents().providers.front(), anpcx::BuildType::Default),
	    anpcx::BuildType::Default);
	File("conanfile.txt", "");
	EXPECT_EQ(
	    anpcx::ResolveBuildType(
	        { .root = Root(), .markers = { "CMakeLists.txt" } }, &anpcx::DefaultComponents().providers.front(), anpcx::BuildType::Default),
	    anpcx::BuildType::Release);
}

TEST_F(Project, GivenDeclaredDependenciesWhenRequestedThenTheyComeFromTheManifestOrTheProjectsFiles)
{
	// Given
	Manifest("fmt = \"*\"\n");
	const auto generated = anpcx::FindProject(anpcx::DefaultComponents(), Root());
	const anpcx::PackageNeeds needs{ .directory = generated->state, .requirements = { { .name = "fmt", .version = "*" } } };
	const auto& conan = anpcx::DefaultComponents().providers.front();

	// When
	const auto own = anpcx::MakePrepareRequest(
	    anpcx::GeneratedProject{ *generated }, conan, { .policies = { .reuse = anpcx::ReusePolicy::Refresh } }, needs);
	CMakeApp();
	File("conanfile.txt", "");
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());
	const auto existing = anpcx::MakePrepareRequest(anpcx::ExistingProject{ *project }, conan, {}, {});

	// Then
	const auto* const declared = std::get_if<anpcx::DeclaredRequirements>(&own.source);
	const auto* const native = std::get_if<anpcx::NativeManifest>(&existing.source);
	ASSERT_TRUE((declared != nullptr) && (native != nullptr));
	EXPECT_EQ(declared->packages.at(0).name, "fmt");
	EXPECT_EQ(own.reuse, anpcx::ReusePolicy::Refresh);
	EXPECT_EQ(native->file, Root() / "conanfile.txt");
}

TEST_F(Project, GivenNoDependenciesWhenSynchronizedThenThereIsNothingToDo)
{
	// Given
	Manifest();

	// When
	const auto synchronized =
	    anpcx::SynchronizeProject(anpcx::DefaultComponents(), *anpcx::FindProject(anpcx::DefaultComponents(), Root()), {});

	// Then
	ASSERT_TRUE(synchronized.has_value()) << synchronized.error().message;
	EXPECT_FALSE(synchronized->has_value());
}

TEST_F(Project, GivenAManifestProjectWhenGeneratingThenWritesACMakeFile)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\nstandard = 20\n");
	fs::create_directories(Root() / "include");
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());

	// When
	const auto source = anpcx::GenerateCMakeLists(*project, { { .findName = "Fmt", .target = "fmt::fmt" } });
	const auto text = anpcx::ReadFile(*source / "CMakeLists.txt").value_or("");

	// Then
	EXPECT_TRUE(text.contains("set(CMAKE_CXX_STANDARD 20)"));
	EXPECT_TRUE(text.contains("find_package(\"Fmt\" \"REQUIRED\")"));
	EXPECT_TRUE(text.contains("target_include_directories"));
	EXPECT_FALSE(anpcx::GenerateCMakeLists({}, {}).has_value());
}

TEST_F(Project, GivenASpecialCharacterInThePathWhenGeneratingThenItIsEscaped)
{
	// Given
	File("a;$b/anpcx.toml", "[project]\nname = \"demo\"\n");
	File("a;$b/src/main.cpp", "");
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root() / "a;$b");

	// When
	const auto source = anpcx::GenerateCMakeLists(*project, {});

	// Then
	EXPECT_TRUE(anpcx::ReadFile(*source / "CMakeLists.txt").value_or("").contains(R"(a\;\$b)"));
}

TEST_F(Project, GivenAMalformedPresetEntryWhenInspectedThenItIsSkipped)
{
	// Given
	CMakeApp();
	File("CMakePresets.json", R"({"configurePresets":[7,{"name":"a"}]})");

	// When
	const auto report = nlohmann::json::parse(anpcx::InspectJson(anpcx::DefaultComponents(), Root()));

	// Then
	EXPECT_EQ(report["presets"], nlohmann::json::array({ "a" }));
}

TEST_F(Project, GivenListedSourcesWhenGeneratingThenUsesThemInPlace)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\nsources = [\"main.cpp\", \"lib\"]\ninclude = [\".\", \"lib\"]\n");
	File("main.cpp", "");
	File("lib/a.cpp", "");
	File("lib/CMakeFiles/probe.cpp", "");
	File("lib/.anpcx/other.cpp", "");
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());

	// When
	const auto source = anpcx::GenerateCMakeLists(*project, {});
	const auto text = anpcx::ReadFile(*source / "CMakeLists.txt").value_or("");

	// Then
	EXPECT_TRUE(text.contains("/main.cpp"));
	EXPECT_TRUE(text.contains("/lib/a.cpp"));
	EXPECT_FALSE(text.contains("probe.cpp"));
	EXPECT_FALSE(text.contains("other.cpp"));
	EXPECT_FALSE(text.contains("CONFIGURE_DEPENDS"));
	EXPECT_TRUE(text.contains("target_include_directories"));
}

TEST_F(Project, GivenAMissingSourceWhenGeneratingThenFails)
{
	// Given
	File("anpcx.toml", "[project]\nname = \"demo\"\nsources = [\"gone.cpp\"]\n");
	const auto project = anpcx::FindProject(anpcx::DefaultComponents(), Root());

	// When
	const auto source = anpcx::GenerateCMakeLists(*project, {});

	// Then
	EXPECT_FALSE(source.has_value());
}
