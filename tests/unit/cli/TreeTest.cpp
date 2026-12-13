#include <TestSupport.h>

#include <cli/Tree.h>

namespace
{
	// app -> spdlog -> fmt, app -> fmt, app -> ninja (build)
	const anpcx::DependencyGraph Graph{ .nodes = { { .name = "app", .dependencies = { 1, 2, 3 } },
		                                           { .name = "spdlog", .version = "1.0", .dependencies = { 2 } },
		                                           { .name = "fmt", .version = "2.0" },
		                                           { .name = "ninja", .version = "3.0", .isBuildTool = true } } };
}

TEST(Tree, GivenAGraphWhenDrawnThenDependenciesAreIndented)
{
	// Given
	const anpcx::TreeView view;

	// When
	const auto text = anpcx::RenderTree(Graph, view);

	// Then
	EXPECT_EQ(text.value_or(""), "app\n|-- spdlog 1.0\n|   `-- fmt 2.0\n|-- fmt 2.0\n`-- ninja 3.0 [build]\n");
}

TEST(Tree, GivenARepeatedSubtreeWhenDrawnThenItIsListedOnce)
{
	// Given
	auto graph = Graph;
	graph.nodes[0].dependencies = { 1, 1 };

	// When
	const auto text = anpcx::RenderTree(graph, {});

	// Then
	EXPECT_EQ(text.value_or(""), "app\n|-- spdlog 1.0\n|   `-- fmt 2.0\n`-- spdlog 1.0 (*)\n");
}

TEST(Tree, GivenADepthWhenDrawnThenDeeperLevelsAreLeftOut)
{
	// Given
	const anpcx::TreeView view{ .depth = 1 };

	// When
	const auto text = anpcx::RenderTree(Graph, view);

	// Then
	EXPECT_EQ(text.value_or(""), "app\n|-- spdlog 1.0\n|-- fmt 2.0\n`-- ninja 3.0 [build]\n");
}

TEST(Tree, GivenAPackageWhenInvertedThenItsDependantsAreShown)
{
	// Given
	const anpcx::TreeView view{ .package = "fmt", .isInverted = true };

	// When
	const auto text = anpcx::RenderTree(Graph, view);

	// Then
	EXPECT_EQ(text.value_or(""), "fmt 2.0\n|-- app\n`-- spdlog 1.0\n    `-- app\n");
}

TEST(Tree, GivenNoPackageWhenInvertedThenStartsFromTheLeaves)
{
	// Given
	const anpcx::TreeView view{ .depth = 0, .isInverted = true };

	// When
	const auto text = anpcx::RenderTree(Graph, view);

	// Then
	EXPECT_EQ(text.value_or(""), "fmt 2.0\nninja 3.0 [build]\n");
}

TEST(Tree, GivenAnUnknownPackageWhenDrawnThenFails)
{
	// Given
	const anpcx::TreeView view{ .package = "zlib" };

	// When
	const auto text = anpcx::RenderTree(Graph, view);

	// Then
	EXPECT_FALSE(text.has_value());
}

TEST(Tree, GivenAGraphWhenPrintedAsJsonThenEveryNodeIsThere)
{
	// Given
	const auto& graph = Graph;

	// When
	const auto text = anpcx::ToJson(graph);

	// Then
	EXPECT_TRUE(text.contains(R"("name": "ninja")")) << text;
	EXPECT_TRUE(text.contains(R"("buildTool": true)")) << text;
}

TEST(Tree, GivenFeaturesWhenDrawnThenTheyFollowTheVersion)
{
	// Given
	const anpcx::DependencyGraph graph{ .nodes = { { .name = "app", .dependencies = { 1 } },
		                                           { .name = "png", .version = "1.6", .features = { "apng", "tools" } } } };

	// When
	const auto text = anpcx::RenderTree(graph, {});

	// Then
	EXPECT_EQ(text.value_or(""), "app\n`-- png 1.6 (apng, tools)\n");
}
