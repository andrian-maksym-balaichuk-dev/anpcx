#pragma once

#include <anpcx/core/Error.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace anpcx
{
	[[nodiscard]] std::optional<std::string> ReadFile(const std::filesystem::path& path);

	// Atomic. Leaves the file and its mtime alone when the content already matches.
	[[nodiscard]] Result<> WriteFile(const std::filesystem::path& path, std::string_view content);

	// Identity of an installed tool: resolved path, size and modification time.
	[[nodiscard]] std::string FileStamp(const std::filesystem::path& path);

	[[nodiscard]] std::filesystem::path CacheRoot();

	[[nodiscard]] bool IsWritable(const std::filesystem::path& directory);

	// Held between anpcx processes; blocks until acquired.
	class FileLock
	{
	public:
		enum class Mode : std::uint8_t
		{
			Exclusive,
			Shared
		};

		explicit FileLock(const std::filesystem::path& path, Mode mode = Mode::Exclusive);
		~FileLock();
		FileLock(const FileLock&) = delete;
		FileLock& operator=(const FileLock&) = delete;
		FileLock(FileLock&&) = delete;
		FileLock& operator=(FileLock&&) = delete;

		// False when the lock file cannot be opened or locked.
		[[nodiscard]] bool IsLocked() const
		{
			return m_isLocked;
		}

	private:
		int m_descriptor;
		bool m_isLocked{ false };
	};

	// Shared while cached files are in use; exclusive to delete them.
	[[nodiscard]] std::filesystem::path CacheUseLock();
}
