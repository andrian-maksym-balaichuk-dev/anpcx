#include <toolchain/Compiler.h>

#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <filesystem>

#include <system_error>

#include <string>

namespace anpcx
{
	// /usr/bin/c++ is a shim: stamp the toolchain it forwards to as well.
	std::string HostToolchainStamp()
	{
		std::error_code error;
		auto developer = std::filesystem::path{ GetEnvironment("DEVELOPER_DIR") };
		if (developer.empty())
		{
			developer = std::filesystem::read_symlink("/var/db/xcode_select_link", error);
		}
		if (developer.empty())
		{
			return {};
		}
		return FileStamp(developer / "usr/bin/clang") + FileStamp(developer / "Toolchains/XcodeDefault.xctoolchain/usr/bin/clang");
	}

	std::string SelectedToolchain()
	{
		std::error_code error;
		return std::filesystem::read_symlink("/var/db/xcode_select_link", error).string();
	}

	void UseInstalledToolchain() {}
}
