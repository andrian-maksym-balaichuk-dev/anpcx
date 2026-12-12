#include <anpcx/package/Vcpkg.h>

#include <anpcx/system/Process.h>

#include <initializer_list>

namespace anpcx
{
	std::optional<std::filesystem::path> FindVcpkgToolchain()
	{
		namespace fs = std::filesystem;
		std::error_code error;
		const auto program = Which("vcpkg");
		for (const auto& root : { fs::path{ GetEnvironment("VCPKG_ROOT") },
		                          program ? fs::canonical(*program, error).parent_path() : fs::path{} })
		{
			auto toolchain = root / "scripts/buildsystems/vcpkg.cmake";
			if (!root.empty() && fs::exists(toolchain, error))
			{
				return toolchain;
			}
		}
		return std::nullopt;
	}
}
