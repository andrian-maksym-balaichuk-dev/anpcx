#include <anpcx/system/FileSystem.h>

#include <anpcx/system/Process.h>

#include <cerrno>
#include <chrono>
#include <fcntl.h>
#include <fstream>
#include <iterator>
#include <sys/file.h>
#include <unistd.h>
#include <utility>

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

	std::string CompilerStamp(const fs::path& compiler)
	{
		auto stamp = FileStamp(compiler);
		// On macOS /usr/bin/c++ is a shim: stamp the toolchain it forwards to as well.
		std::error_code error;
		auto developer = fs::path{ GetEnvironment("DEVELOPER_DIR") };
		if (developer.empty())
		{
			developer = fs::read_symlink("/var/db/xcode_select_link", error);
		}
		if (!developer.empty())
		{
			stamp += FileStamp(developer / "usr/bin/clang");
			stamp += FileStamp(developer / "Toolchains/XcodeDefault.xctoolchain/usr/bin/clang");
		}
		for (const auto* const variable : { "SDKROOT", "MACOSX_DEPLOYMENT_TARGET" })
		{
			stamp += '\0';
			stamp += GetEnvironment(variable);
		}
		return stamp;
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

	fs::path CacheRoot()
	{
		if (const auto chosen = GetEnvironment("ANPCX_CACHE_DIR"); !chosen.empty())
		{
			return fs::absolute(chosen);
		}
		const fs::path home{ GetEnvironment("HOME") };
#ifdef __APPLE__
		return home / "Library/Caches/anpcx";
#else
		if (const auto cache = GetEnvironment("XDG_CACHE_HOME"); !cache.empty())
		{
			return fs::path{ cache } / "anpcx";
		}
		return home / ".cache/anpcx";
#endif
	}

	bool IsWritable(const fs::path& directory)
	{
		return access(directory.c_str(), W_OK) == 0;
	}

	fs::path CacheUseLock()
	{
		std::error_code error;
		fs::create_directories(CacheRoot(), error);
		return CacheRoot() / "use.lock";
	}

	Result<FileLock> FileLock::Acquire(const fs::path& path, const Mode mode)
	{
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open is the POSIX interface
		FileLock lock{ open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644) };
		const auto operation = (mode == Mode::Shared) ? LOCK_SH : LOCK_EX;
		auto status = -1;
		if (lock.m_descriptor >= 0)
		{
			while (((status = flock(lock.m_descriptor, operation)) != 0) && (errno == EINTR)) {}
		}
		if (status != 0)
		{
			return Fail("cannot lock " + path.string());
		}
		return lock;
	}

	FileLock::FileLock(FileLock&& other) noexcept : m_descriptor{ std::exchange(other.m_descriptor, -1) } {}

	FileLock& FileLock::operator=(FileLock&& other) noexcept
	{
		std::swap(m_descriptor, other.m_descriptor); // `other` closes what this one held
		return *this;
	}

	FileLock::~FileLock()
	{
		if (m_descriptor >= 0)
		{
			close(m_descriptor);
		}
	}
}
