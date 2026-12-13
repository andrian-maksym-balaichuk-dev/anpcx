#include <cli/Commands.h>

#include <TestSupport.h>

#include <application/Planner.h>
#include <composition/Registry.h>

#include <application/BuildService.h>

#include <build/systems/cmake/Build.h>
#include <package/providers/vcpkg/Vcpkg.h>

namespace
{
	namespace fs = std::filesystem;

	// A stand-in toolchain that records what CMake was told; real CMake runs it.
	class Vcpkg : public anpcx::test::SandboxTest
	{
	protected:
		void SetUp() override
		{
			CMakeApp(
			    "x",
			    "if(NOT FROM_VCPKG)\nmessage(FATAL_ERROR \"no vcpkg\")\nendif()\n"
			    "if(VCPKG_CHAINLOAD_TOOLCHAIN_FILE)\ninclude(${VCPKG_CHAINLOAD_TOOLCHAIN_FILE})\nendif()\n");
			File("vcpkg.json", "{}");
			File("vcpkg/scripts/buildsystems/vcpkg.cmake", "set(FROM_VCPKG 1)\n");
			SetEnvironment("VCPKG_ROOT", (Root() / "vcpkg").string());
		}

		anpcx::Result<anpcx::BuildResult> Run(const anpcx::BuildOptions& options = { .toolOutput = anpcx::OutputRouting::Stderr })
		{
			return anpcx::Build(anpcx::DefaultComponents(), *anpcx::FindProject(anpcx::DefaultComponents(), Root()), options);
		}
	};
}

TEST_F(Vcpkg, GivenAVcpkgManifestWhenBuiltThenCMakeUsesItsToolchainAndTheUsersOwn)
{
	// Given
	File("mine.cmake", "file(WRITE \"${CMAKE_SOURCE_DIR}/chained\" \"\")\n");

	// When
	const auto report = Run({ .definitions = { "CMAKE_TOOLCHAIN_FILE=mine.cmake" }, .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
	EXPECT_TRUE(fs::exists(Root() / "chained"));
}

TEST_F(Vcpkg, GivenTheUsersOwnVcpkgToolchainWhenBuiltThenItIsNotReplaced)
{
	// Given
	File("own/vcpkg.cmake", "set(FROM_VCPKG 1)\n");
	SetEnvironment("VCPKG_ROOT", (Root() / "nowhere").string());

	// When
	const auto report =
	    Run({ .definitions = { "CMAKE_TOOLCHAIN_FILE=" + (Root() / "own/vcpkg.cmake").string() },
	          .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	ASSERT_TRUE(report.has_value()) << report.error().message;
}

TEST_F(Vcpkg, GivenWhatVcpkgCannotDoWhenBuiltThenSaysSo)
{
	// Given
	SetEnvironment("VCPKG_ROOT", std::nullopt);
	Hide({ "vcpkg" });

	// When
	const auto absent = Run({ .components = { .provider = "vcpkg" } });
	const auto offline =
	    Run({ .components = { .provider = "vcpkg" }, .policies = { .network = anpcx::NetworkPolicy::Offline } });
	const auto unknown = Run({ .components = { .provider = "apt" } });
	const auto conan = Run({ .components = { .provider = "conan" } });
	const auto system = Run({ .components = { .system = "bazel" } });
	const auto meson = Run({ .components = { .system = "meson" } });
	fs::remove(Root() / "CMakeLists.txt");
	File("anpcx.toml", "[project]\nname = \"app\"\n");
	const auto generated = Run({ .components = { .provider = "vcpkg" } });

	// Then
	EXPECT_TRUE(absent.error().message.contains("VCPKG_ROOT"));
	EXPECT_EQ(offline.error().kind, anpcx::ErrorKind::NotImplemented);
	EXPECT_EQ(unknown.error().kind, anpcx::ErrorKind::Usage);
	EXPECT_FALSE(conan.has_value());
	EXPECT_FALSE(system.has_value());
	EXPECT_FALSE(meson.has_value());
	EXPECT_EQ(generated.error().kind, anpcx::ErrorKind::NotImplemented);
}

TEST_F(Vcpkg, GivenOnlyVcpkgOnThePathWhenLookedForThenItsToolchainIsFound)
{
	// Given
	SetEnvironment("VCPKG_ROOT", std::nullopt);
	const auto program = Tool("vcpkg", "true\n");
	File("tools/scripts/buildsystems/vcpkg.cmake", "");

	// When
	const auto toolchain = anpcx::FindVcpkgToolchain();

	// Then
	EXPECT_EQ(toolchain, program.parent_path() / "scripts/buildsystems/vcpkg.cmake");
}

TEST_F(Vcpkg, GivenAVcpkgProjectWhenAskedToSyncOrRunAFileThenRefuses)
{
	// Given
	const auto execute = [](const std::vector<std::string>& arguments) {
		return anpcx::RunCommand(*anpcx::ParseOptions(arguments));
	};

	// When
	const auto sync = execute({ "sync", "--provider", "vcpkg" });
	const auto lock = execute({ "lock" });
	const auto file = execute({ "run", "main.cpp", "--system", "meson" });

	// Then
	EXPECT_EQ(sync.error().kind, anpcx::ErrorKind::NotImplemented);
	EXPECT_EQ(lock.error().kind, anpcx::ErrorKind::NotImplemented);
	EXPECT_EQ(file.error().kind, anpcx::ErrorKind::Usage);
}

TEST_F(Vcpkg, GivenADetectedManifestWhenVcpkgIsMissingThenItIsNotSkipped)
{
	// Given
	SetEnvironment("VCPKG_ROOT", std::nullopt);
	Hide({ "vcpkg" });

	// When
	const auto report = Run();

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_TRUE(report.error().message.contains("--provider none"));
}

TEST_F(Vcpkg, GivenAPresetWhenBuiltThenVcpkgIsAddedUnlessThePresetHasIt)
{
	// Given
	File("own/vcpkg.cmake", "set(FROM_VCPKG 1)\n");
	File(
	    "CMakePresets.json",
	    R"({"version":6,"configurePresets":[{"name":"plain","generator":"Ninja"},)"
	    R"({"name":"has","generator":"Ninja","toolchainFile":"own/vcpkg.cmake"}]})");

	// When
	const auto added = Run({ .preset = "plain", .toolOutput = anpcx::OutputRouting::Stderr });
	SetEnvironment("VCPKG_ROOT", (Root() / "nowhere").string());
	const auto kept = Run({ .preset = "has", .toolOutput = anpcx::OutputRouting::Stderr });

	// Then
	EXPECT_TRUE(added.has_value()) << added.error().message;
	EXPECT_TRUE(kept.has_value()) << kept.error().message;
}
