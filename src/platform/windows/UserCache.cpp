#include <platform/FileSystem.h>

#include <platform/Environment.h>

namespace anpcx
{
	std::filesystem::path UserCacheDirectory()
	{
		return std::filesystem::path{ GetEnvironment("LOCALAPPDATA") };
	}
}
