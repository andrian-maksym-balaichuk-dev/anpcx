#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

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
		std::string code;                      /**< stable name for programs; empty means the kind's own */
		std::vector<std::string> suggestion;   /**< a command that may help, as an argument vector */
		std::string file;                    /**< the file at fault; may be empty */
		std::size_t line{ 0 };               /**< its line, from 1; 0 when unknown */
	};
}
