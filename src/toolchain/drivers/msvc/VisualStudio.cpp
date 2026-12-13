#include <toolchain/drivers/msvc/VisualStudio.h>

#include <core/Text.h>
#include <platform/FileSystem.h>

#include <algorithm>
#include <vector>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		std::string Joined(const std::vector<fs::path>& directories)
		{
			std::string text;
			for (const auto& directory : directories)
			{
				std::error_code error;
				if (fs::is_directory(directory, error))
				{
					text += (text.empty() ? "" : ";") + fs::path{ directory }.make_preferred().string();
				}
			}
			return text;
		}

		// The newest SDK that has headers; a directory may be left from a removed one. All versions are 10.0.<5 digits>.0.
		std::string NewestKit(const fs::path& kits)
		{
			std::string newest;
			std::error_code error;
			for (fs::directory_iterator it{ kits / "Include", error }, end; !error && (it != end); it.increment(error))
			{
				std::error_code missing;
				if (fs::exists(it->path() / "um/windows.h", missing))
				{
					newest = std::max(newest, it->path().filename().string());
				}
			}
			return newest;
		}
	}

	std::optional<Environment> VisualStudioEnvironment(const fs::path& installation, const fs::path& kits, const Architecture architecture)
	{
		const auto isArm = architecture == Architecture::Arm64;
		const std::string target{ isArm ? "arm64" : "x64" };
		const auto version = ReadFile(installation / "VC/Auxiliary/Build/Microsoft.VCToolsVersion.default.txt").value_or("");
		const auto tools = installation / "VC/Tools/MSVC" / Trim(version);
		const auto compiler = tools / "bin" / ("Host" + target) / target;
		const auto kit = NewestKit(kits);
		std::error_code error;
		if (version.empty() || kit.empty() || !fs::exists(compiler / "cl.exe", error))
		{
			return std::nullopt;
		}
		const auto headers = kits / "Include" / kit;
		const auto libraries = kits / "Lib" / kit;
		return Environment{
			{ "INCLUDE",
			  Joined({ tools / "include", headers / "ucrt", headers / "shared", headers / "um", headers / "winrt", headers / "cppwinrt" }) },
			{ "LIB", Joined({ tools / "lib" / target, libraries / "ucrt" / target, libraries / "um" / target }) },
			// The SDK has rc and mt, which CMake needs; the last one has clang-cl when that is installed.
			{ "PATH", Joined({ compiler, kits / "bin" / kit / target, installation / "VC/Tools/Llvm" / (isArm ? "ARM64" : "x64") / "bin" }) }
		};
	}
}
