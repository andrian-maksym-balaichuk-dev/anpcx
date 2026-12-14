#pragma once

#include <core/Result.h>
#include <platform/FileLock.h>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>

namespace anpcx
{
	/**
	 * @brief Where anpcx keeps what it shares between projects; `ANPCX_CACHE_DIR` overrides it.
	 *
	 * @return The cache directory.
	 */
	[[nodiscard]] std::filesystem::path CacheRoot();

	/**
	 * @brief Names the lock that is shared while cached files are in use and exclusive to delete them. Creates the
	 *        cache directory.
	 *
	 * @return The lock file.
	 */
	[[nodiscard]] std::filesystem::path CacheUseLock();

	/**
	 * @brief Holds `cache clean` off.
	 *
	 * @return The lease; empty only when there is no cache at all. A cache that exists but cannot be locked is an
	 *         error.
	 */
	[[nodiscard]] Result<std::optional<FileLock>> HoldCache();

	/**
	 * @brief Holds `cache clean` off one directory of the cache, while what is in it runs.
	 *
	 * @param entry A directory under `scripts` or `projects`; the lock file stands beside it.
	 * @return The lease, or why it cannot be taken.
	 */
	[[nodiscard]] Result<FileLock> HoldEntry(const std::filesystem::path& entry);

	/**
	 * @brief Measures the regular files in the cache.
	 *
	 * @return Their size in bytes.
	 */
	[[nodiscard]] std::uintmax_t CacheBytes();

	/**
	 * @brief Deletes what anpcx put into the cache when nothing is building from it. Entries whose program is running
	 *        are kept.
	 *
	 * @param isWaiting Wait for builds in progress to end.
	 * @return How many were kept, empty when builds are using the cache and nothing was removed, or an error when the cache cannot be locked or a part of it cannot be deleted; the other parts are gone then.
	 */
	[[nodiscard]] Result<std::optional<std::size_t>> ClearCache(bool isWaiting);
}
