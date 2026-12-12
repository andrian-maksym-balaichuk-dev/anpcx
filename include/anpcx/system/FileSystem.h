#pragma once

#include <anpcx/core/Error.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace Anpcx
{
	[[nodiscard]] std::optional<std::string> ReadFile(const std::filesystem::path& path);

	// Atomic. Leaves the file and its mtime alone when the content already matches.
	[[nodiscard]] Result<> WriteFile(const std::filesystem::path& path, std::string_view content);

	// Identity of an installed tool: resolved path, size and modification time.
	[[nodiscard]] std::string FileStamp(const std::filesystem::path& path);

	[[nodiscard]] std::filesystem::path CacheRoot();

	[[nodiscard]] bool IsWritable(const std::filesystem::path& directory);

	// Exclusive between anpcx processes; blocks until acquired.
	class FileLock
	{
	public:
		explicit FileLock(const std::filesystem::path& path);
		~FileLock();
		FileLock(const FileLock&) = delete;
		FileLock& operator=(const FileLock&) = delete;
		FileLock(FileLock&&) = delete;
		FileLock& operator=(FileLock&&) = delete;

	private:
		int m_descriptor;
	};
}
