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

	// `path` with a suffix no other writer uses, for staging next to the target.
	[[nodiscard]] std::filesystem::path TemporarySibling(const std::filesystem::path& path);

	// Identity of the toolchain behind a compiler: the file, what an Apple shim forwards to, and the SDK.
	[[nodiscard]] std::string CompilerStamp(const std::filesystem::path& compiler);

	// Identity of an installed tool: resolved path, size and modification time.
	[[nodiscard]] std::string FileStamp(const std::filesystem::path& path);

	[[nodiscard]] std::filesystem::path CacheRoot();

	[[nodiscard]] bool IsWritable(const std::filesystem::path& directory);

	// An advisory lock between anpcx processes. It exists only while it is held.
	class FileLock
	{
	public:
		enum class Mode : std::uint8_t
		{
			Exclusive,
			Shared
		};

		// Blocks until acquired; fails when the lock file cannot be opened or locked.
		[[nodiscard]] static Result<FileLock> Acquire(const std::filesystem::path& path, Mode mode = Mode::Exclusive);

		~FileLock();
		FileLock(const FileLock&) = delete;
		FileLock& operator=(const FileLock&) = delete;
		FileLock(FileLock&& other) noexcept;
		FileLock& operator=(FileLock&& other) noexcept;

	private:
		explicit FileLock(const int descriptor) : m_descriptor{ descriptor } {}

		int m_descriptor;
	};

	// Shared while cached files are in use; exclusive to delete them.
	[[nodiscard]] std::filesystem::path CacheUseLock();
}
