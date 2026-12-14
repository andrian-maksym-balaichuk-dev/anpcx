#pragma once

#include <core/Result.h>

#include <cstdint>
#include <filesystem>

namespace anpcx
{
	/**
	 * @brief An advisory lock between anpcx processes. It exists only while it is held, and outlives a killed anpcx
	 *        until the tools that anpcx started have ended.
	 */
	class FileLock
	{
	public:
		/**
		 * @brief Many holders may share a lock; an exclusive one is alone.
		 */
		enum class Mode : std::uint8_t
		{
			Exclusive,
			Shared,
			TryExclusive /**< exclusive, but fails at once when the lock is held */
		};

		/**
		 * @brief Blocks until the lock is held.
		 *
		 * @param path Lock file, created when absent.
		 * @param mode Shared or exclusive.
		 * @return The lock, or an error when the file cannot be opened or locked.
		 */
		[[nodiscard]] static Result<FileLock> Acquire(const std::filesystem::path& path, Mode mode = Mode::Exclusive);

		/**
		 * @brief Releases the lock.
		 */
		~FileLock();
		/**
		 * @brief A lock has one owner.
		 */
		FileLock(const FileLock&) = delete;
		/**
		 * @brief A lock has one owner.
		 */
		FileLock& operator=(const FileLock&) = delete;
		/**
		 * @brief Takes over a lock.
		 *
		 * @param other Holds nothing afterwards.
		 */
		FileLock(FileLock&& other) noexcept;
		/**
		 * @brief Exchanges locks.
		 *
		 * @param other Releases what this one held.
		 * @return This lock.
		 */
		FileLock& operator=(FileLock&& other) noexcept;

	private:
		/**
		 * @brief Wraps a native handle.
		 *
		 * @param handle A descriptor or a HANDLE, as the platform's source defines it.
		 */
		explicit FileLock(const std::intptr_t handle) : m_handle{ handle } {}

		std::intptr_t m_handle;
	};
}
