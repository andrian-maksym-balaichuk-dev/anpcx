#include <platform/FileSystem.h>

#include <platform/Environment.h>

namespace anpcx
{
	namespace fs = std::filesystem;

	fs::path UserCacheDirectory()
	{
		return fs::path{ GetEnvironment("HOME") } / "Library/Caches";
	}
}
