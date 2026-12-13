#include <platform/FileSystem.h>

#include <platform/Environment.h>
#include <platform/windows/Windows.h>

#include <knownfolders.h>
#include <objbase.h>
#include <shlobj.h>

namespace anpcx
{
	std::filesystem::path UserCacheDirectory()
	{
		if (const auto local = GetEnvironment("LOCALAPPDATA"); !local.empty())
		{
			return local;
		}
		// A service or a cleaned environment has no such variable.
		PWSTR folder{ nullptr };
		std::filesystem::path found;
		if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &folder)))
		{
			found = folder;
		}
		CoTaskMemFree(folder);
		return found;
	}
}
