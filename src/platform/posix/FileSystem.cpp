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
		auto stamp = FileStamp(path);
		struct stat status{};
		if (stat(path.c_str(), &status) == 0)
		{
#ifdef __APPLE__
			const auto& changed = status.st_ctimespec;
#else
			const auto& changed = status.st_ctim;
#endif
			stamp += ":" + std::to_string(changed.tv_sec) + "." + std::to_string(changed.tv_nsec);
		}
		return stamp;
	}

	bool IsWritable(const std::filesystem::path& directory)
	{
		return access(directory.c_str(), W_OK) == 0;
	}
}
