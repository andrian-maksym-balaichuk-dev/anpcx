#include <artifact/Cache.h>

#include <platform/FileSystem.h>
#include <platform/Process.h>

namespace anpcx
{
	namespace fs = std::filesystem;

	fs::path CacheRoot()
	{
		if (const auto chosen = GetEnvironment("ANPCX_CACHE_DIR"); !chosen.empty())
		{
			return fs::absolute(chosen);
		}
		return UserCacheDirectory() / "anpcx";
	}

	fs::path CacheUseLock()
	{
		std::error_code error;
		fs::create_directories(CacheRoot(), error);
		return CacheRoot() / "use.lock";
	}

	Result<std::optional<FileLock>> HoldCache()
	{
		auto lease = FileLock::Acquire(CacheUseLock(), FileLock::Mode::Shared);
		if (lease)
		{
			return std::optional{ std::move(*lease) };
		}
		std::error_code error;
		if (!fs::exists(CacheRoot(), error) && (!error || (error == std::errc::not_a_directory)))
		{
			return std::optional<FileLock>{};
		}
		return std::unexpected{ lease.error() };
	}

	std::uintmax_t CacheBytes()
	{
		std::uintmax_t bytes{ 0 };
		std::error_code error;
		for (fs::recursive_directory_iterator it{ CacheRoot(), error }, end; !error && (it != end); it.increment(error))
		{
			if (it->is_regular_file(error) && !it->is_symlink(error))
			{
				bytes += it->file_size(error);
			}
		}
		return bytes;
	}

	Result<> ClearCache()
	{
		ANPCX_TRY(inUse, FileLock::Acquire(CacheUseLock()));
		static_cast<void>(inUse); // held to the end of the scope
		// The lock file stays: another process may be waiting on it.
		std::string problem;
		for (const auto* const sub : { "scripts", "envs", "projects", "compilers" })
		{
			std::error_code error;
			fs::remove_all(CacheRoot() / sub, error);
			if (error && problem.empty())
			{
				problem = "cannot clean " + (CacheRoot() / sub).string() + ": " + error.message();
			}
		}
		return problem.empty() ? Result<>{} : Fail(problem);
	}
}
