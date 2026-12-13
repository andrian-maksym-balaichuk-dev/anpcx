#include <platform/FileSystem.h>

#include <platform/Native.h>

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

	bool IsWritable(const std::filesystem::path& directory)
	{
		return access(directory.c_str(), W_OK) == 0;
	}
}
