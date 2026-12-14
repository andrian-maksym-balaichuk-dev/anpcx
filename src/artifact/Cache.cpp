#include <artifact/Cache.h>

#include <platform/FileSystem.h>
#include <platform/Process.h>

#include <algorithm>
#include <string_view>
#include <vector>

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

	namespace
	{
		constexpr std::string_view LeaseSuffix{ ".lease" };
	}

	Result<FileLock> HoldEntry(const fs::path& entry)
	{
		auto lease = entry;
		lease += LeaseSuffix;
		return FileLock::Acquire(lease, FileLock::Mode::Shared);
	}

	Result<std::optional<std::size_t>> ClearCache(const bool isWaiting)
	{
		const auto inUse = FileLock::Acquire(CacheUseLock(), isWaiting ? FileLock::Mode::Exclusive : FileLock::Mode::TryExclusive);
		if (!inUse)
		{
			// Busy, not broken: the lock can still be shared with whoever holds it.
			if (!isWaiting && FileLock::Acquire(CacheUseLock(), FileLock::Mode::Shared))
			{
				return std::optional<std::size_t>{};
			}
			return std::unexpected{ inUse.error() };
		}
		std::string problem;
		std::size_t kept{ 0 };
		const auto remove = [&](const fs::path& path) {
			std::error_code error;
			fs::remove_all(path, error);
			if (error && problem.empty())
			{
				problem = "cannot clean " + path.string() + ": " + error.message();
			}
		};
		for (const auto* const sub : { "scripts", "projects" })
		{
			std::vector<fs::path> entries;
			std::error_code error;
			for (fs::directory_iterator it{ CacheRoot() / sub, error }, end; !error && (it != end); it.increment(error))
			{
				const auto isLease = it->path().extension() == LeaseSuffix;
				entries.push_back(isLease ? fs::path{ it->path() }.replace_extension() : it->path());
			}
			// Nobody can be waiting on a lease: taking one needs the use lock.
			std::ranges::sort(entries);
			entries.erase(std::ranges::unique(entries).begin(), entries.end());
			for (const auto& entry : entries)
			{
				auto lease = entry;
				lease += LeaseSuffix;
				const auto unused = FileLock::Acquire(lease, FileLock::Mode::TryExclusive);
				if (unused)
				{
					remove(entry);
					remove(lease);
				}
				else
				{
					++kept;
				}
			}
			fs::remove(CacheRoot() / sub, error); // only when nothing was kept
		}
		for (const auto* const sub : { "envs", "compilers" }) { remove(CacheRoot() / sub); }
		if (!problem.empty())
		{
			return Fail(problem);
		}
		return std::optional{ kept };
	}
}
