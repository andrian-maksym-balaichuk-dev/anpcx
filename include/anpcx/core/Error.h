#pragma once

#include <cstdint>
#include <expected>
#include <string>
#include <utility>

// Macros because both return from the enclosing function.
// NOLINTBEGIN(cppcoreguidelines-macro-usage,bugprone-macro-parentheses)
#define ANPCX_TRY(variable, expression)                                                                                   \
	auto variable##Result = (expression);                                                                              \
	if (!variable##Result)                                                                                             \
	{                                                                                                                  \
		return std::unexpected(variable##Result.error());                                                              \
	}                                                                                                                  \
	auto& variable = *variable##Result

#define ANPCX_CHECK(expression)                                                                                           \
	if (const auto checked = (expression); !checked)                                                                   \
	{                                                                                                                  \
		return std::unexpected(checked.error());                                                                       \
	}
// NOLINTEND(cppcoreguidelines-macro-usage,bugprone-macro-parentheses)

namespace Anpcx
{
	// The values are the process exit codes of `anpcx`.
	enum class ErrorKind : std::uint8_t
	{
		Failed = 1,
		Usage = 2,
		Environment = 3,
		NotImplemented = 4
	};

	struct Error
	{
		std::string message;
		ErrorKind kind{ ErrorKind::Environment };
	};

	template <class T = void> using Result = std::expected<T, Error>;

	[[nodiscard]] inline std::unexpected<Error> Fail(std::string message, ErrorKind kind = ErrorKind::Environment)
	{
		return std::unexpected(Error{ .message = std::move(message), .kind = kind });
	}
}
