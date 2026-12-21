#pragma once

#include <core/Result.h>
#include <platform/FileLock.h>

#include <cstdint>
#include <filesystem>
#include <iosfwd>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace anpcx
{
	/**
	 * @brief Reads a regular file.
	 *
	 * @param path The file.
	 * @return Its contents; empty when it cannot be read.
	 */
	[[nodiscard]] std::optional<std::string> ReadFile(const std::filesystem::path& path);

	/**
	 * @brief Asks whether a directory holds a build file.
	 *
	 * @param directory Where to look.
	 * @param marker A file name, or "*.ext" for any file with that extension.
	 * @return Whether one exists.
	 */
	[[nodiscard]] inline bool HasFile(const std::filesystem::path& directory, const std::string_view marker)
	{
		std::error_code error;
		if (!marker.starts_with("*."))
		{
			return std::filesystem::exists(directory / marker, error);
		}
		std::filesystem::directory_iterator it{ directory, error };
		for (const std::filesystem::directory_iterator end; !error && (it != end); it.increment(error))
		{
			if (it->path().extension() == marker.substr(1))
			{
				return true;
			}
		}
		return false;
	}

	/**
	 * @brief Where a growing file ended.
	 */
	struct FileMark
	{
		std::uintmax_t size{ 0 };
		std::string tail; /**< its last bytes */
		/** The file itself, still readable after another replaces it; empty on Windows, where holding it would stop that. */
		std::shared_ptr<std::ifstream> held;
		std::optional<std::string> snapshot; /**< on Windows the log must be closed before Ninja replaces it */
	};

	/**
	 * @brief Notes the end of a file before a possible replacement.
	 *
	 * @param path The file; an absent one counts as empty.
	 * @return The mark.
	 */
	[[nodiscard]] FileMark MarkEnd(const std::filesystem::path& path);

	/**
	 * @brief Reads what was appended to a file.
	 *
	 * @param path The file.
	 * @param mark Its earlier end.
	 * @return The new part; empty optional when the file was rewritten instead.
	 */
	[[nodiscard]] std::optional<std::string> ReadAppended(const std::filesystem::path& path, const FileMark& mark);

	/**
	 * @brief Reads the marked file again, even when another file has taken its name since.
	 *
	 * @param mark Its earlier end.
	 * @return The contents; empty optional when the file was not kept.
	 */
	[[nodiscard]] std::optional<std::string> ReadMarked(const FileMark& mark);

	/**
	 * @brief Writes atomically; leaves the file and its time alone when the content already matches.
	 *
	 * @param path The file.
	 * @param content New content.
	 * @return An error when it cannot be written.
	 */
	[[nodiscard]] Result<> WriteFile(const std::filesystem::path& path, std::string_view content);

	/**
	 * @brief Names a staging path next to a target that no other writer uses.
	 *
	 * @param path The target.
	 * @return The staging path.
	 */
	[[nodiscard]] std::filesystem::path TemporarySibling(const std::filesystem::path& path);

	/**
	 * @brief Identifies an installed tool by resolved path, size and modification time.
	 *
	 * @param path The file.
	 * @return The stamp.
	 */
	[[nodiscard]] std::string FileStamp(const std::filesystem::path& path);

	/**
	 * @brief As FileStamp, and also changes when the content is replaced and the old modification time restored.
	 *        Copying or unpacking a file changes it too, so it suits only records of this machine's files.
	 *
	 * @param path The file.
	 * @return The stamp.
	 */
	[[nodiscard]] std::string ChangeStamp(const std::filesystem::path& path);

	/**
	 * @brief Where this system keeps a user's caches, e.g. ~/.cache.
	 *
	 * @return The directory.
	 */
	[[nodiscard]] std::filesystem::path UserCacheDirectory();

	/**
	 * @brief Asks whether this process may write into a directory.
	 *
	 * @param directory The directory.
	 * @return Whether it may.
	 */
	[[nodiscard]] bool IsWritable(const std::filesystem::path& directory);
}
