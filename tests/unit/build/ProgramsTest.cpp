#include <TestSupport.h>

#include <build/Programs.h>

namespace
{
	class Programs : public anpcx::test::SandboxTest
	{};
}

TEST_F(Programs, GivenObjectsAndLibrariesBesideAProgramWhenListedThenOnlyTheProgramIsNamed)
{
	// Given files that start alike
	for (const auto* const name : { "app", "main.o", "libapp.so", "libapp.dylib" })
	{
		File(
		    name,
		    "\x7F"
		    "ELF");
	}
	File("notes.txt", "text");

	// When
	const auto found = anpcx::ProgramsIn(Root());

	// Then
	EXPECT_EQ(found, std::vector<std::string>{ "app" });
}
