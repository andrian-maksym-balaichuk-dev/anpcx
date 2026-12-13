#include <platform/FileSystem.h>

#include <platform/Native.h>

#include <sys/stat.h>
#include <unistd.h>

namespace anpcx
{
	int ProcessId()
	{
		return getpid();
	}

	std::error_code MoveOver(const std::filesystem::path& from, const std::filesystem::path& to)
	{
		std::error_code error;
		std::filesystem::rename(from, to, error);
		return error;
	}

	std::string ChangeStamp(const std::filesystem::path& path)
	{
		// One stat, not FileStamp's walk along the path: a cached run asks about hundreds of headers. It follows
		// links, and a link pointed elsewhere reaches another inode.
		struct stat status{};
		if (stat(path.c_str(), &status) != 0)
		{
			return "missing";
		}
#ifdef __APPLE__
		const auto& written = status.st_mtimespec;
		const auto& changed = status.st_ctimespec;
#else
		const auto& written = status.st_mtim;
		const auto& changed = status.st_ctim;
#endif
		auto stamp = std::to_string(status.st_dev);
		for (const auto value : { static_cast<long long>(status.st_ino), static_cast<long long>(status.st_size),
		                          static_cast<long long>(written.tv_sec), static_cast<long long>(written.tv_nsec),
		                          static_cast<long long>(changed.tv_sec), static_cast<long long>(changed.tv_nsec) })
		{
			stamp += ':' + std::to_string(value);
		}
		return stamp;
	}

	bool IsWritable(const std::filesystem::path& directory)
	{
		return access(directory.c_str(), W_OK) == 0;
	}
}
