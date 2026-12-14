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
		// Not O_CLOEXEC: children inherit the lock, so when anpcx is killed it is held until the last tool it started,
		// which may still be writing, is gone.
		// NOLINTNEXTLINE(cppcoreguidelines-pro-type-vararg,android-cloexec-open): open is the POSIX interface
		FileLock lock{ open(path.c_str(), O_CREAT | O_RDWR, 0644) };
		const auto descriptor = static_cast<int>(lock.m_handle);
		auto operation = (mode == Mode::Shared) ? LOCK_SH : LOCK_EX;
		if (mode == Mode::TryExclusive)
		{
			operation |= LOCK_NB;
		}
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
			// Closing is not enough: a daemon that a tool left running, such as sccache's, still has a copy.
			flock(static_cast<int>(m_handle), LOCK_UN);
			close(static_cast<int>(m_handle));
		}
	}
}
