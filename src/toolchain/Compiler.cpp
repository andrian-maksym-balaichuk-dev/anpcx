#include <toolchain/Compiler.h>

#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

namespace anpcx
{
	Result<std::string> CompilerMacros(const std::filesystem::path& compiler, const Language language)
	{
		std::string macros;
		const auto* const name = (language == Language::C) ? "c" : "c++";
		ANPCX_TRY(code, Run({ .arguments = { compiler.string(), "-dM", "-E", "-x", name, std::string{ NullDevice } }, .capture = &macros }));
		if (code != 0)
		{
			return Fail(compiler.string() + " does not list its macros");
		}
		return macros;
	}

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
