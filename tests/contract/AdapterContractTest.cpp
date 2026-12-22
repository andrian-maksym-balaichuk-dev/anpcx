#include <TestSupport.h>

#include <application/BuildService.h>
#include <application/Planner.h>
#include <application/SupportService.h>
#include <application/SyncService.h>
#include <composition/Registry.h>

#include <map>

// What every registered component must do. A new build system needs an entry in `Projects()`; providers are
// covered from their own registry entry.
namespace
{
	namespace fs = std::filesystem;
	using Files = std::map<std::string, std::string>;

	// A minimal program per build system that returns 7.
	const std::map<std::string_view, Files>& Projects()
	{
		static const std::map<std::string_view, Files> fixtures{
			{ "cmake",
			  { { "CMakeLists.txt", "cmake_minimum_required(VERSION 3.20)\nproject(app CXX)\nadd_executable(app main.cpp)\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "meson", { { "meson.build", "project('app', 'cpp')\nexecutable('app', 'main.cpp')\n" }, { "main.cpp", "int main() { return 7; }\n" } } },
			{ "make", { { "Makefile", "app: main.cpp\n\t$(CXX) $(CPPFLAGS) -o app main.cpp $(LDLIBS)\n" }, { "main.cpp", "int main() { return 7; }\n" } } },
			{ "ninja-build",
			  { { "build.ninja", "rule cxx\n  command = $${CXX:-c++} $$CPPFLAGS -o $out $in $$LDLIBS\nbuild app: cxx main.cpp\ndefault app\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "scons", { { "SConstruct", "Program('app', 'main.cpp')\n" }, { "main.cpp", "int main() { return 7; }\n" } } },
			{ "premake",
			  { { "premake5.lua", "workspace \"app\"\n  configurations { \"Debug\", \"Release\" }\nproject \"app\"\n  kind \"ConsoleApp\"\n  language \"C++\"\n  files { \"main.cpp\" }\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "bazel", { { "MODULE.bazel", "" }, { "main.cpp", "int main() { return 7; }\n" } } },
			{ "gn",
			  { { ".gn", "buildconfig = \"//BUILDCONFIG.gn\"\n" },
			    { "BUILDCONFIG.gn", "set_default_toolchain(\"//:host\")\n" },
			    { "BUILD.gn",
			      "toolchain(\"host\") {\n  tool(\"cxx\") {\n    depfile = \"{{output}}.d\"\n    depsformat = "
			      "\"gcc\"\n    command = \"c++ -MMD -MF $depfile {{defines}} -c {{source}} -o {{output}}\"\n    "
			      "outputs = [ \"{{source_out_dir}}/{{source_name_part}}.o\" ]\n  }\n  tool(\"link\") {\n    command = "
			      "\"c++ {{inputs}} -o {{output}}\"\n    outputs = [ \"{{root_out_dir}}/{{target_output_name}}\" ]\n  "
			      "}\n  tool(\"stamp\") {\n    command = \"touch {{output}}\"\n  }\n}\nexecutable(\"app\") {\n  "
			      "sources = [ \"main.cpp\" ]\n}\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "msbuild",
			  { { "app.vcxproj",
			      "<?xml version=\"1.0\" encoding=\"utf-8\"?>\n<Project DefaultTargets=\"Build\" "
			      "xmlns=\"http://schemas.microsoft.com/developer/msbuild/2003\">\n  <ItemGroup "
			      "Label=\"ProjectConfigurations\">\n    <ProjectConfiguration "
			      "Include=\"Debug|x64\"><Configuration>Debug</Configuration><Platform>x64</Platform></"
			      "ProjectConfiguration>\n    <ProjectConfiguration "
			      "Include=\"Release|x64\"><Configuration>Release</Configuration><Platform>x64</Platform></"
			      "ProjectConfiguration>\n  </ItemGroup>\n  <PropertyGroup Label=\"Globals\">\n    "
			      "<ProjectGuid>{5C2A52A4-0B6F-4A63-8E0B-6C1D8B0F6A11}</ProjectGuid>\n    <Platform "
			      "Condition=\"'$(Platform)' == ''\">x64</Platform>\n  </PropertyGroup>\n  <Import "
			      "Project=\"$(VCTargetsPath)\\Microsoft.Cpp.Default.props\" />\n  <PropertyGroup "
			      "Label=\"Configuration\">\n    <ConfigurationType>Application</ConfigurationType>\n    "
			      "<PlatformToolset>$(DefaultPlatformToolset)</PlatformToolset>\n  </PropertyGroup>\n  <Import "
			      "Project=\"$(VCTargetsPath)\\Microsoft.Cpp.props\" />\n  <ItemGroup><ClCompile Include=\"main.cpp\" "
			      "/></ItemGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n</Project>\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "xcode",
			  { { "app.xcodeproj/project.pbxproj",
			      "// !$*UTF8*$!\n{\n	archiveVersion = 1;\n	classes = {\n	};\n	objectVersion = 56;\n	"
			      "objects = {\n		A1000001 /* main.cpp in Sources */ = {isa = PBXBuildFile; fileRef = A1000002 "
			      "/* main.cpp */; };\n		A1000002 /* main.cpp */ = {isa = PBXFileReference; lastKnownFileType = "
			      "sourcecode.cpp.cpp; path = main.cpp; sourceTree = \"<group>\"; };\n		A1000003 /* app */ = {isa "
			      "= PBXFileReference; explicitFileType = \"compiled.mach-o.executable\"; includeInIndex = 0; path = "
			      "app; sourceTree = BUILT_PRODUCTS_DIR; };\n		A1000004 = {isa = PBXGroup; children = (A1000002, "
			      "A1000005); sourceTree = \"<group>\"; };\n		A1000005 /* Products */ = {isa = PBXGroup; "
			      "children = (A1000003); name = Products; sourceTree = \"<group>\"; };\n		A1000006 /* app */ = "
			      "{isa = PBXNativeTarget; buildConfigurationList = A1000010; buildPhases = (A1000007); buildRules = "
			      "(); dependencies = (); name = app; productName = app; productReference = A1000003; productType = "
			      "\"com.apple.product-type.tool\"; };\n		A1000007 /* Sources */ = {isa = PBXSourcesBuildPhase; "
			      "buildActionMask = 2147483647; files = (A1000001); runOnlyForDeploymentPostprocessing = 0; };\n	"
			      "	A1000008 /* Project object */ = {isa = PBXProject; attributes = {}; buildConfigurationList = "
			      "A1000009; compatibilityVersion = \"Xcode 14.0\"; developmentRegion = en; hasScannedForEncodings = "
			      "0; knownRegions = (en); mainGroup = A1000004; productRefGroup = A1000005; projectDirPath = \"\"; "
			      "projectRoot = \"\"; targets = (A1000006); };\n		A1000009 = {isa = XCConfigurationList; "
			      "buildConfigurations = (A100000A, A100000B); defaultConfigurationIsVisible = 0; "
			      "defaultConfigurationName = Release; };\n		A100000A /* Debug */ = {isa = XCBuildConfiguration; "
			      "buildSettings = {ONLY_ACTIVE_ARCH = YES; SDKROOT = macosx; }; name = Debug; };\n		A100000B /* "
			      "Release */ = {isa = XCBuildConfiguration; buildSettings = {SDKROOT = macosx; }; name = Release; "
			      "};\n		A1000010 = {isa = XCConfigurationList; buildConfigurations = (A1000011, A1000012); "
			      "defaultConfigurationIsVisible = 0; defaultConfigurationName = Release; };\n		A1000011 /* Debug "
			      "*/ = {isa = XCBuildConfiguration; buildSettings = {PRODUCT_NAME = app; }; name = Debug; };\n		"
			      "A1000012 /* Release */ = {isa = XCBuildConfiguration; buildSettings = {PRODUCT_NAME = app; }; name "
			      "= Release; };\n	};\n	rootObject = A1000008;\n}\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "buck2", { { ".buckconfig", "" }, { "main.cpp", "int main() { return 7; }\n" } } },
			{ "xmake",
			  { { "xmake.lua", "target(\"app\")\n  set_kind(\"binary\")\n  add_files(\"main.cpp\")\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "autotools",
			  { { "configure.ac", "AC_INIT([app], [1])\nAM_INIT_AUTOMAKE([foreign])\nAC_PROG_CXX\nAC_CONFIG_FILES([Makefile])\nAC_OUTPUT\n" },
			    { "Makefile.am", "bin_PROGRAMS = app\napp_SOURCES = main.cpp\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "qmake",
			  { { "app.pro", "CONFIG += console\nCONFIG -= app_bundle qt\nSOURCES += main.cpp\n" },
			    { "main.cpp", "int main() { return 7; }\n" } } },
			{ "direct", { { "main.cpp", "int main() { return 7; }\n" } } }
		};
		return fixtures;
	}

	class Contract : public anpcx::test::SandboxTest
	{
	protected:
		static const anpcx::Components& All()
		{
			return anpcx::DefaultComponents();
		}

		anpcx::Project ProjectWith(const std::string& directory, const Files& files)
		{
			for (const auto& [name, content] : files) { File((fs::path{ directory } / name).string(), content); }
			const auto project = anpcx::FindProject(All(), Root() / directory);
			EXPECT_TRUE(project.has_value()) << directory;
			return project.value_or(anpcx::Project{});
		}
	};

	class ProviderContract : public Contract, public ::testing::WithParamInterface<std::size_t>
	{
	protected:
		static const anpcx::ProviderEntry& Provider()
		{
			return All().providers[GetParam()];
		}
	};

	// The first program a system's fixture cannot do without and that is not installed.
	std::string MissingTool(const anpcx::SystemDescriptor& system)
	{
		// The program that is found on a machine with only the command line tools stops at once.
		if ((system.id.value == "xcode") &&
		    anpcx::Run({ .arguments = { "xcodebuild", "-version" }, .output = anpcx::OutputRouting::Stderr }).value_or(1) != 0)
		{
			return "a working xcodebuild";
		}
		if (system.id.value == "buck2")
		{
			return "a prelude and toolchains; test_buck2.py stands in for buck2";
		}
		if (system.id.value == "bazel")
		{
			return "the network; test_bazel.py covers it";
		}
		std::vector<std::string_view> programs{ system.executables.begin(), system.executables.end() };
		if (system.traits.Has(anpcx::SystemTrait::AnyExecutable))
		{
			const auto isFound = [](const std::string_view program) { return anpcx::Which(program).has_value(); };
			return std::ranges::any_of(programs, isFound) ? "" : std::string{ programs.front() };
		}
		// Not named by the descriptor, because `anpcx <id>` does not run them.
		for (const auto& [id, program] : { std::pair{ "autotools", "autoreconf" }, std::pair{ "qmake", "make" },
		                                   std::pair{ "premake", "make" }, std::pair{ "gn", "ninja" } })
		{
			if (system.id.value == id)
			{
				programs.emplace_back(program);
			}
		}
		for (const auto program : programs)
		{
			if (!anpcx::Which(program))
			{
				return std::string{ program };
			}
		}
		return {};
	}

	class SystemContract : public Contract, public ::testing::WithParamInterface<std::size_t>
	{
	protected:
		static const anpcx::SystemEntry& System()
		{
			return All().systems[GetParam()];
		}

		static bool IsSingleFile()
		{
			return System().descriptor.traits.Has(anpcx::SystemTrait::SingleFile);
		}
	};
}

TEST_F(Contract, GivenTheRegistryWhenDescribedThenEveryComponentIsListed)
{
	// Given
	const auto& components = All();

	// When
	const auto support = anpcx::DescribeSupport(components);

	// Then
	EXPECT_EQ(support.providers.size(), components.providers.size());
	EXPECT_EQ(support.systems.size(), components.systems.size());
	EXPECT_EQ(support.generators.size(), components.generators.size());
	EXPECT_EQ(support.caches.size(), components.caches.size());
	EXPECT_EQ(support.compilers.size(), components.compilers.size());
	EXPECT_EQ(support.tools.size(), components.tools.size());
}

TEST_P(ProviderContract, GivenItsEntryWhenReadThenItCanAtLeastPrepare)
{
	// Given
	const auto& provider = Provider();

	// When
	const auto& descriptor = provider.descriptor;

	// Then
	EXPECT_NE(provider.prepare, nullptr);
	EXPECT_NE(provider.isAvailable, nullptr);
	EXPECT_FALSE(descriptor.manifestName.empty());
}

TEST_P(ProviderContract, GivenItsMarkerWhenSelectingThenItIsDetected)
{
	if (Provider().descriptor.markers.empty())
	{
		GTEST_SKIP() << "has no manifest of its own; it is named, or it installs what anpcx.toml lists";
	}
	for (const auto marker : Provider().descriptor.markers)
	{
		// Given
		const auto project =
		    ProjectWith(std::string{ marker } + ".d", { { "CMakeLists.txt", "" }, { std::string{ marker }, "" } });

		// When
		const auto detected = anpcx::SelectProvider(All(), project, "");
		const auto named = anpcx::SelectProvider(All(), project, std::string{ Provider().descriptor.id.value });

		// Then
		ASSERT_TRUE(detected.has_value() && named.has_value());
		EXPECT_EQ(*detected, &Provider());
		EXPECT_EQ(*named, &Provider());
	}
}

TEST_P(ProviderContract, GivenNothingToInstallWhenPreparedThenTheEnvironmentIsEmpty)
{
	for (const auto integration :
	     { anpcx::IntegrationKind::Toolchain, anpcx::IntegrationKind::MachineFile, anpcx::IntegrationKind::CompilerFlags })
	{
		if (!Provider().descriptor.produces.Has(integration))
		{
			continue;
		}
		// Given
		const anpcx::PrepareRequest request{ .directory = Root() / "state", .integration = anpcx::DefaultIntegration(integration) };

		// When
		const auto environment = Provider().prepare(request);

		// Then
		ASSERT_TRUE(environment.has_value()) << environment.error().message;
		EXPECT_TRUE(std::holds_alternative<anpcx::NoIntegration>(environment->integration));
		EXPECT_EQ(environment->status, anpcx::EnvironmentStatus::Reused);
	}
}

TEST_P(ProviderContract, GivenNothingToInstallWhenAskedForItsGraphThenThereIsNone)
{
	if (Provider().graph == nullptr)
	{
		GTEST_SKIP() << "shows no graph";
	}
	// Given
	const anpcx::PrepareRequest request{ .directory = Root() / "state" };

	// When
	const auto graph = Provider().graph(request);

	// Then
	ASSERT_TRUE(graph.has_value()) << graph.error().message;
	EXPECT_FALSE(graph->has_value());
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_P(ProviderContract, GivenAMissingOperationWhenAskedForThenSaysSo)
{
	if ((Provider().lock != nullptr) && (Provider().sync != nullptr))
	{
		GTEST_SKIP() << "supports every operation";
	}
	if (Provider().descriptor.markers.empty())
	{
		GTEST_SKIP() << "has no manifest of its own";
	}
	// Given
	const auto project =
	    ProjectWith("app", { { "CMakeLists.txt", "" }, { std::string{ Provider().descriptor.markers.front() }, "" } });

	// When
	const auto locked = anpcx::LockProject(
	    All(), project, { .components = { .provider = std::string{ Provider().descriptor.id.value } } }, anpcx::PinPolicy::Keep);
	const auto synced = anpcx::SynchronizeProject(All(), project, {}); // detected, not named

	// Then
	if (Provider().lock == nullptr)
	{
		ASSERT_FALSE(locked.has_value());
		EXPECT_EQ(locked.error().kind, anpcx::ErrorKind::NotImplemented);
	}
	if (Provider().sync == nullptr)
	{
		ASSERT_FALSE(synced.has_value());
		EXPECT_EQ(synced.error().kind, anpcx::ErrorKind::NotImplemented);
	}
}

TEST_P(ProviderContract, GivenABackendItCannotFeedWhenNamedThenRefuses)
{
	for (const auto& backend : All().systems)
	{
		const auto& system = backend.descriptor;
		if (system.markers.empty() || Provider().descriptor.markers.empty() || Provider().descriptor.produces.Has(system.consumes))
		{
			continue;
		}
		// Given
		const auto project = ProjectWith(
		    std::string{ system.id.value },
		    { { std::string{ system.markers.front() }, "" }, { std::string{ Provider().descriptor.markers.front() }, "" } });

		// When
		const auto report =
		    anpcx::Build(All(), project, { .components = { .provider = std::string{ Provider().descriptor.id.value } } });

		// Then
		ASSERT_FALSE(report.has_value());
		EXPECT_EQ(report.error().kind, anpcx::ErrorKind::NotImplemented) << report.error().message;
	}
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_P(SystemContract, GivenItsProjectWhenBuiltThenTheProgramRuns)
{
	ASSERT_TRUE(Projects().contains(System().descriptor.id.value))
	    << "add a fixture project for " << System().descriptor.id.value;
	if (const auto missing = MissingTool(System().descriptor); !missing.empty())
	{
		GTEST_SKIP() << "needs " << missing;
	}

	// Given
	const auto& files = Projects().at(System().descriptor.id.value);
	anpcx::Result<anpcx::BuildResult> report;
	fs::path program;

	// When
	if (IsSingleFile())
	{
		for (const auto& [name, content] : files) { File(name, content); }
		report = anpcx::BuildFile(All(), Root() / files.begin()->first, {}, {});
		ASSERT_TRUE(report.has_value()) << report.error().message;
		program = report->executable;
	}
	else
	{
		const auto project = ProjectWith("app", files);
		report = anpcx::Build(All(), project, { .toolOutput = anpcx::OutputRouting::Stderr });
		ASSERT_TRUE(report.has_value()) << report.error().message;
		ASSERT_NE(System().findExecutable, nullptr);
		const auto found = System().findExecutable(*report, "");
		ASSERT_TRUE(found.has_value()) << found.error().message;
		program = *found;
	}

	// Then
	EXPECT_EQ(anpcx::Run({ .arguments = { program.string() } }), 7);
}

TEST_P(SystemContract, GivenItsBuildFileWhenSelectingThenItIsDetected)
{
	if (IsSingleFile())
	{
		GTEST_SKIP() << "has no build file";
	}
	// Given
	const auto project = ProjectWith("app", { { std::string{ System().descriptor.markers.front() }, "" } });

	// When
	const auto detected = anpcx::SelectSystem(All(), project, "");

	// Then
	ASSERT_TRUE(detected.has_value()) << detected.error().message;
	EXPECT_EQ(*detected, &System());
}

TEST_P(SystemContract, GivenAnOptionItDoesNotSupportWhenBuiltThenIsAUsageError)
{
	if (IsSingleFile() || System().descriptor.traits.Has(anpcx::SystemTrait::Presets))
	{
		GTEST_SKIP() << "takes presets";
	}
	// Given
	const auto project = ProjectWith("app", { { std::string{ System().descriptor.markers.front() }, "" } });

	// When
	const auto report = anpcx::Build(All(), project, { .preset = "p" });

	// Then
	ASSERT_FALSE(report.has_value());
	EXPECT_EQ(report.error().kind, anpcx::ErrorKind::Usage);
}

// NOLINTNEXTLINE(readability-function-cognitive-complexity): the count is from the assertion macros
TEST_F(Contract, GivenEveryGeneratorWhenAskedForACommandThenItStartsWithTheProgram)
{
	for (const auto& generator : All().generators)
	{
		if (generator.command == nullptr)
		{
			continue;
		}
		// Given
		const anpcx::ExecuteRequest request{ .program = "tool", .directory = Root(), .target = "app" };

		// When
		const auto command = generator.command(request);

		// Then
		ASSERT_FALSE(command.empty());
		EXPECT_EQ(command.front(), "tool");
		EXPECT_EQ(command.back(), "app");
		EXPECT_EQ(generator.steps == nullptr, generator.log.empty());
	}
}

TEST_F(Contract, GivenEveryCompilerCacheWhenReadThenAnEmptyLogCountsNothing)
{
	for (const auto& cache : All().caches)
	{
		// Given
		ASSERT_FALSE(cache.descriptor.executables.empty());

		// When
		const auto statistics = (cache.read != nullptr) ? cache.read("") : anpcx::CacheStatistics{};

		// Then
		EXPECT_EQ(statistics.hits + statistics.misses, 0);
		EXPECT_EQ(cache.read == nullptr, cache.statisticsVariable.empty());
	}
}

INSTANTIATE_TEST_SUITE_P(
    Registry,
    ProviderContract,
    ::testing::Range(std::size_t{ 0 }, anpcx::DefaultComponents().providers.size()),
    [](const auto& parameter) {
	    auto name = std::string{ anpcx::DefaultComponents().providers[parameter.param].descriptor.id.value };
	    std::ranges::replace(name, '-', '_');
	    return name;
    });

INSTANTIATE_TEST_SUITE_P(Registry, SystemContract, ::testing::Range(std::size_t{ 0 }, anpcx::DefaultComponents().systems.size()), [](const auto& parameter) {
	// A test name has letters, digits and underscores only.
	auto name = std::string{ anpcx::DefaultComponents().systems[parameter.param].descriptor.id.value };
	std::ranges::replace(name, '-', '_');
	return name;
});

TEST_F(Contract, GivenEveryCompilerWhenAskedForACommandThenItNamesTheFiles)
{
	for (const auto& compiler : All().compilers)
	{
		// Given
		const anpcx::CompileRequest request{ .compiler = "cxx", .source = "main.cpp", .output = "app" };

		// When
		const auto command = compiler.compile(request);
		const auto linked = compiler.link(request);

		// Then
		EXPECT_FALSE(compiler.descriptor.executables.empty()) << compiler.descriptor.name;
		EXPECT_EQ(command.front(), "cxx");
		EXPECT_TRUE(std::ranges::contains(command, "main.cpp") && std::ranges::contains(command, "-c"));
		EXPECT_TRUE(std::ranges::contains(linked, "main.cpp") && std::ranges::contains(linked, "app"));
	}
}
