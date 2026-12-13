#include <TestSupport.h>

#include <toolchain/drivers/msvc/VisualStudio.h>

namespace
{
	// The files anpcx looks for, as the installers of Visual Studio and the SDK lay them out.
	class VisualStudio : public anpcx::test::SandboxTest
	{
	protected:
		VisualStudio()
		{
			File("vs/VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt", "14.44.35207\r\n");
			File("vs/VC/Tools/MSVC/14.44.35207/bin/Hostx64/x64/cl.exe", "");
			File("vs/VC/Tools/MSVC/14.44.35207/include/vector", "");
			File("vs/VC/Tools/MSVC/14.44.35207/lib/x64/msvcrt.lib", "");
			File("kits/Include/10.0.22621.0/um/windows.h", "");
			File("kits/Include/10.0.26100.0/um/windows.h", "");
			File("kits/Include/10.0.99999.0/ucrt/stdio.h", ""); // left over: it has no windows.h
			File("kits/Lib/10.0.26100.0/um/x64/kernel32.lib", "");
			File("kits/bin/10.0.26100.0/x64/rc.exe", "");
		}

		[[nodiscard]] std::optional<anpcx::Environment> Find(const anpcx::Architecture architecture = anpcx::Architecture::X64) const
		{
			return anpcx::VisualStudioEnvironment(Root() / "vs", Root() / "kits", architecture);
		}

		[[nodiscard]] std::string In(const std::string& relative) const
		{
			return (Root() / relative).make_preferred().string();
		}
	};
}

TEST_F(VisualStudio, GivenAnInstallationWhenReadThenNamesItsNewestCompleteSdk)
{
	// Given
	const std::string tools{ "vs/VC/Tools/MSVC/14.44.35207/" };

	// When
	const auto environment = Find().value_or(anpcx::Environment{});

	// Then
	EXPECT_EQ(environment.at("INCLUDE"), In(tools + "include") + ";" + In("kits/Include/10.0.26100.0/um"));
	EXPECT_EQ(environment.at("LIB"), In(tools + "lib/x64") + ";" + In("kits/Lib/10.0.26100.0/um/x64"));
	EXPECT_EQ(environment.at("PATH"), In(tools + "bin/Hostx64/x64") + ";" + In("kits/bin/10.0.26100.0/x64"));
}

TEST_F(VisualStudio, GivenAnIncompleteInstallationWhenReadThenIsNotUsed)
{
	// Given
	const auto otherArchitecture = Find(anpcx::Architecture::Arm64);

	// When
	std::filesystem::remove_all(Root() / "kits");
	const auto withoutSdk = Find();
	std::filesystem::remove_all(Root() / "vs");
	const auto withoutCompiler = Find();

	// Then
	EXPECT_FALSE(otherArchitecture.has_value());
	EXPECT_FALSE(withoutSdk.has_value());
	EXPECT_FALSE(withoutCompiler.has_value());
}
