#pragma once

#include <cstdint>
#include <string>

namespace anpcx
{
	/**
	 * @brief The values are the process exit codes of `anpcx`.
	 */
	enum class ErrorKind : std::uint8_t
	{
		Failed = 1,
		Usage = 2,
		Environment = 3,
		NotImplemented = 4
	};

	/**
	 * @brief Why an operation failed, and with which exit code.
	 */
	struct Error
	{
		std::string message;
		ErrorKind kind{ ErrorKind::Environment };
	};
}
