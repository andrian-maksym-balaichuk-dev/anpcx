#include <anpcx/system/FileSystem.h>

#include <anpcx/system/Process.h>

#include <cerrno>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <sys/file.h>
#include <unistd.h>

namespace Anpcx
{
	namespace Fs = std::filesystem;

	std::optional<std::string> ReadFile(const Fs::path& path)
	{
		std::error_code error;
		std::ifstream input{ path, std::ios::binary };
		if (!input || !Fs::is_regular_file(path, error))
		{
			return std::nullopt;
		}
		return std::string{ std::istreambuf_iterator<char>{ input }, {} };
	}

	Result<> WriteFile(const Fs::path& path, const std::string_view content)
	{
		if (ReadFile(path) == content)
		{
			return {};
		}
		std::error_code error;
		if (path.has_parent_path())
		{
			Fs::create_directories(path.parent_path(), error);
		}
		auto temporary = path;
		temporary += ".tmp" + std::to_string(getpid());
		{
			std::ofstream output{ temporary, std::ios::binary };
			output << content;
			output.close();
			if (!output)
			{
				return Fail("cannot write " + path.string());
			}
		}
		Fs::rename(temporary, path, error);
		if (error)
		{
			return Fail("cannot write " + path.string() + ": " + error.message());
		}
		return {};
	}

	std::string FileStamp(const Fs::path& path)
	{
		std::error_code error;
		const auto real = Fs::canonical(path, error);
		if (error)
		{
			return path.string() + ":missing";
		}
		const auto size = Fs::file_size(real, error);
		const auto time = Fs::last_write_time(real, error).time_since_epoch().count();
		return real.string() + ":" + std::to_string(size) + ":" + std::to_string(static_cast<long long>(time));
	}

	Fs::path CacheRoot()
	{
		if (const auto chosen = GetEnvironment("ANPCX_CACHE_DIR"); !chosen.empty())
		{
			return Fs::absolute(chosen);
		}
		const Fs::path home{ GetEnvironment("HOME") };
#ifdef __APPLE__
		return home / "Library/Caches/anpcx";
#else
		if (const auto cache = GetEnvironment("XDG_CACHE_HOME"); !cache.empty())
		{
			return Fs::path{ cache } / "anpcx";
		}
		return home / ".cache/anpcx";
#endif
	}

	bool IsWritable(const Fs::path& directory)
	{
		return access(directory.c_str(), W_OK) == 0;
	}

	FileLock::FileLock(const Fs::path& path)
	: // NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open is the POSIX interface
	  m_descriptor{ open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644) }
	{
		while ((m_descriptor >= 0) && (flock(m_descriptor, LOCK_EX) != 0) && (errno == EINTR)) {}
	}

	FileLock::~FileLock()
	{
		if (m_descriptor >= 0)
		{
			close(m_descriptor);
		}
	}
}
