#include <anpcx/core/Makefile.h>

#include <gtest/gtest.h>

#include <string>
#include <vector>

using Words = std::vector<std::string>;

TEST(Makefile, GivenReferencesWhenParsedThenExpandsThem)
{
	// Given
	const auto* const text = "# c\nnot an assignment\nA_X = \\\n\t-lfoo\nB = \\\n\t$(A_X) \\\n\tbar\nC = $(MISSING)\n";

	// When
	const auto variables = anpcx::ParseMakeVariables(text, {});

	// Then
	EXPECT_EQ(variables.at("B"), (Words{ "-lfoo", "bar" }));
	EXPECT_TRUE(variables.at("C").empty());
}

TEST(Makefile, GivenReferencesInsideAWordWhenParsedThenKeepsOneWord)
{
	// Given
	const auto* const text =
	    "ALL = $(DIRS)\nDIRS = $(FLAG)$(ROOT)/include\nROOT = /with space/p\nLOOP = $(LOOP)\nOPEN = x$(FLAG\n";

	// When
	const auto variables = anpcx::ParseMakeVariables(text, { { "FLAG", { "-I" } } });

	// Then
	EXPECT_EQ(variables.at("ALL"), (Words{ "-I/with space/p/include" }));
	EXPECT_TRUE(variables.at("LOOP").empty());
	EXPECT_EQ(variables.at("OPEN"), (Words{ "x$(FLAG" }));
}

TEST(Makefile, GivenADependencyFileWhenParsedThenListsPrerequisites)
{
	// Given
	const auto* const text = "out: /a/main.cpp \\\n  /with\\ space/h.h \\\r\n /c\\#.h\td\\\\e.h\n";

	// When
	const auto headers = anpcx::ParseDependencyFile(text);

	// Then
	EXPECT_EQ(headers, (Words{ "/a/main.cpp", "/with space/h.h", "/c#.h", "d\\e.h" }));
}
