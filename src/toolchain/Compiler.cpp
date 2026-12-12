#include <toolchain/Compiler.h>

#include <platform/FileSystem.h>
#include <platform/Process.h>

namespace anpcx
{
	std::string CompilerStamp(const std::filesystem::path& compiler)
	{
		auto stamp = FileStamp(compiler) + HostToolchainStamp();
		for (const auto* const variable : { "SDKROOT", "MACOSX_DEPLOYMENT_TARGET" })
		{
			stamp += '\0';
			stamp += GetEnvironment(variable);
		}
		return stamp;
	}
}
