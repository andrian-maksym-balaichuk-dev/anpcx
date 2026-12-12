#include <platform/FileSystem.h>

#include <platform/Environment.h>

#include <chrono>
#include <fstream>
#include <iterator>
#include <unistd.h>

namespace anpcx
{
	namespace fs = std::filesystem;

	std::optional<std::string> ReadFile(const fs::path& path)
	{
		std::error_code error;
		std::ifstream input{ path, std::ios::binary };
		if (!input || !fs::is_regular_file(path, error))
		{
			return std::nullopt;
		}
		return std::string{ std::istreambuf_iterator<char>{ input }, {} };
	}

	Result<> WriteFile(const fs::path& path, const std::string_view content)
	{
		if (ReadFile(path) == content)
		{
			return {};
		}
		std::error_code error;
		if (path.has_parent_path())
		{
			fs::create_directories(path.parent_path(), error);
		}
		const auto temporary = TemporarySibling(path);
		{
			std::ofstream output{ temporary, std::ios::binary };
			output << content;
			output.close();
			if (!output)
			{
				return Fail("cannot write " + path.string());
			}
		}
		fs::rename(temporary, path, error);
		if (error)
		{
			const auto message = error.message();
			fs::remove(temporary, error);
			return Fail("cannot write " + path.string() + ": " + message);
		}
		return {};
	}

	fs::path TemporarySibling(const fs::path& path)
	{
		// Not the process id alone: containers sharing a cache reuse process ids.
		auto temporary = path;
		temporary += ".tmp" + std::to_string(getpid()) + "-" +
		    std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
		return temporary;
	}

	std::string FileStamp(const fs::path& path)
	{
		std::error_code error;
		const auto real = fs::canonical(path, error);
		if (error)
		{
			return path.string() + ":missing";
		}
		const auto size = fs::file_size(real, error);
		const auto time = fs::last_write_time(real, error).time_since_epoch().count();
		return real.string() + ":" + std::to_string(size) + ":" + std::to_string(static_cast<long long>(time));
	}

	bool IsWritable(const fs::path& directory)
	{
		return access(directory.c_str(), W_OK) == 0;
	}
}
