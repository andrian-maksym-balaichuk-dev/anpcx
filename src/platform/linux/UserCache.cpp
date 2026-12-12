#include <platform/FileSystem.h>

#include <platform/Environment.h>

namespace anpcx
{
	namespace fs = std::filesystem;

	fs::path UserCacheDirectory()
	{
		if (const auto cache = GetEnvironment("XDG_CACHE_HOME"); !cache.empty())
		{
			return cache;
		}
		return fs::path{ GetEnvironment("HOME") } / ".cache";
	}
}
