#include <toolchain/Compiler.h>

#include <core/Text.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <platform/windows/Windows.h>
#include <toolchain/drivers/msvc/VisualStudio.h>

#include <array>
#include <string>

namespace anpcx
{
	namespace
	{
		std::filesystem::path WindowsKits()
		{
			std::array<wchar_t, MAX_PATH> root{};
			DWORD bytes{ sizeof(root) };
			const auto status = RegGetValueW(
			    HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows Kits\\Installed Roots", L"KitsRoot10",
			    RRF_RT_REG_SZ | RRF_SUBKEY_WOW6432KEY, nullptr, root.data(), &bytes);
			return (status == ERROR_SUCCESS) ? std::filesystem::path{ root.data() } : std::filesystem::path{};
		}
	}

	std::string HostToolchainStamp()
	{
		return {};
	}

	std::string SelectedToolchain()
	{
		return {};
	}

	void UseInstalledToolchain()
	{
		// The Visual Studio Installer always puts vswhere here.
		const auto locator = std::filesystem::path{ GetEnvironment("ProgramFiles(x86)") } / "Microsoft Visual Studio/Installer/vswhere.exe";
		const auto* const component = (CurrentArchitecture() == Architecture::Arm64) ?
		    "Microsoft.VisualStudio.Component.VC.Tools.ARM64" :
		    "Microsoft.VisualStudio.Component.VC.Tools.x86.x64";
		std::string installation;
		const auto code =
		    Run({ .arguments = { locator.string(), "-latest", "-products", "*", "-requires", component, "-property",
		                         "installationPath", "-utf8", "-nologo" },
		          .capture = &installation });
		if ((code != 0) || Trim(installation).empty())
		{
			return;
		}
		const auto environment = VisualStudioEnvironment(Trim(installation), WindowsKits(), CurrentArchitecture());
		if (!environment)
		{
			return;
		}
		for (const auto& [name, value] : *environment)
		{
			const auto inherited = GetEnvironment(name);
			SetEnvironmentVariableW(Widen(name).c_str(), Widen(inherited.empty() ? value : value + ';' + inherited).c_str());
		}
	}
}
