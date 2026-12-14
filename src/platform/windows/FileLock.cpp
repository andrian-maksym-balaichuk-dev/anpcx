#include <platform/FileLock.h>

#include <platform/windows/Windows.h>

#include <utility>

namespace anpcx
{
	namespace
	{
		HANDLE Native(const std::intptr_t handle)
		{
			return reinterpret_cast<HANDLE>(handle); // NOLINT: the one conversion back
		}

		constexpr std::intptr_t None{ -1 }; // INVALID_HANDLE_VALUE
	}

	Result<FileLock> FileLock::Acquire(const std::filesystem::path& path, const Mode mode)
	{
		const auto file = CreateFileW(
		    path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
		    OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
		FileLock lock{ reinterpret_cast<std::intptr_t>(file) }; // NOLINT
		OVERLAPPED whole{};
		DWORD flags = (mode == Mode::Shared) ? 0 : LOCKFILE_EXCLUSIVE_LOCK;
		if (mode == Mode::TryExclusive)
		{
			flags |= LOCKFILE_FAIL_IMMEDIATELY;
		}
		if ((lock.m_handle == None) || (LockFileEx(file, flags, 0, MAXDWORD, MAXDWORD, &whole) == 0))
		{
			return Fail("cannot lock " + path.string());
		}
		return lock;
	}

	FileLock::FileLock(FileLock&& other) noexcept : m_handle{ std::exchange(other.m_handle, None) } {}

	FileLock& FileLock::operator=(FileLock&& other) noexcept
	{
		std::swap(m_handle, other.m_handle); // `other` closes what this one held
		return *this;
	}

	FileLock::~FileLock()
	{
		if (m_handle != None)
		{
			CloseHandle(Native(m_handle)); // releases the lock
		}
	}
}
