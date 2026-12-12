#pragma once

#include <cstdint>

namespace anpcx
{
	/**
	 * @brief Whether remote package servers may be contacted.
	 */
	enum class NetworkPolicy : std::uint8_t
	{
		Online,
		Offline
	};

	/**
	 * @brief Whether the user allows anpcx.lock to change.
	 */
	enum class LockPolicy : std::uint8_t
	{
		Update,
		Locked
	};

	/**
	 * @brief Whether a finished environment with the same inputs is used again.
	 */
	enum class ReusePolicy : std::uint8_t
	{
		Reuse,
		Refresh
	};

	/**
	 * @brief Whether an install records what it resolved in anpcx.lock.
	 */
	enum class LockWrite : std::uint8_t
	{
		Keep, /**< the project's own manifest rules; `lock` writes the file */
		Record
	};

	/**
	 * @brief Whether `lock` keeps versions that are already locked.
	 */
	enum class PinPolicy : std::uint8_t
	{
		Keep,
		Resolve
	};

	/**
	 * @brief Whether the user named a component or anpcx chose it.
	 */
	enum class SelectionMode : std::uint8_t
	{
		Automatic,
		Explicit
	};
}
