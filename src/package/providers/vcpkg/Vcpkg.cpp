#include <package/providers/vcpkg/Vcpkg.h>

#include <platform/Environment.h>
#include <platform/Process.h>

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

	Result<PackageEnvironment> VcpkgProvider::Prepare(const PrepareRequest& request)
	{
		// The user's own vcpkg setup, by -D, environment or preset, is left as it is.
		const auto* const own = std::get_if<ToolchainRequest>(&request.integration);
		if (!std::holds_alternative<NativeManifest>(request.source) || (own == nullptr) || (own->user.filename() == "vcpkg.cmake"))
		{
			return PackageEnvironment{};
		}
		if (request.network == NetworkPolicy::Offline)
		{
			return Fail("--offline is not supported with vcpkg", ErrorKind::NotImplemented);
		}
		ANPCX_CHECK(RejectPresetToolchain(*own, "vcpkg.cmake", "vcpkg.json needs vcpkg's"));
		// A preset that already uses vcpkg's toolchain keeps it.
		if (!own->presets.empty())
		{
			return PackageEnvironment{};
		}
		const auto toolchain = FindVcpkgToolchain();
		if (!toolchain)
		{
			return Fail("vcpkg.json needs vcpkg: set VCPKG_ROOT or put vcpkg on PATH, or pass --provider none");
		}
		return PackageEnvironment{ .integration = ToolchainFile{ .path = *toolchain, .chainloadVariable = "VCPKG_CHAINLOAD_TOOLCHAIN_FILE" } };
	}

	bool VcpkgProvider::IsAvailable()
	{
		return FindVcpkgToolchain().has_value();
	}
}
