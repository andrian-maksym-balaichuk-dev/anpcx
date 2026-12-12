#include <platform/FileLock.h>

#include <cerrno>
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#include <utility>

namespace anpcx
{
	Result<FileLock> FileLock::Acquire(const std::filesystem::path& path, const Mode mode)
	{
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg): open is the POSIX interface
		FileLock lock{ open(path.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0644) };
		const auto descriptor = static_cast<int>(lock.m_handle);
		const auto operation = (mode == Mode::Shared) ? LOCK_SH : LOCK_EX;
		auto status = -1;
		if (descriptor >= 0)
		{
			while (((status = flock(descriptor, operation)) != 0) && (errno == EINTR)) {}
		}
		if (status != 0)
		{
			return Fail("cannot lock " + path.string());
		}
		return lock;
	}

	FileLock::FileLock(FileLock&& other) noexcept : m_handle{ std::exchange(other.m_handle, -1) } {}

	FileLock& FileLock::operator=(FileLock&& other) noexcept
	{
		std::swap(m_handle, other.m_handle); // `other` closes what this one held
		return *this;
	}

	FileLock::~FileLock()
	{
		if (m_handle >= 0)
		{
			close(static_cast<int>(m_handle));
		}
	}
}
