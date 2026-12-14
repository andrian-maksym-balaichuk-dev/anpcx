#pragma once

#include <core/Error.h>

#include <expected>
#include <utility>

// Macros because both return from the enclosing function.
// NOLINTBEGIN(cppcoreguidelines-macro-usage,bugprone-macro-parentheses)
#define ANPCX_TRY(variable, expression)                                                                                \
	auto variable##Result = (expression);                                                                              \
	if (!variable##Result)                                                                                             \
	{                                                                                                                  \
		return std::unexpected(variable##Result.error());                                                              \
	}                                                                                                                  \
	auto& variable = *variable##Result

#define ANPCX_CHECK(expression)                                                                                        \
	if (const auto checked = (expression); !checked)                                                                   \
	{                                                                                                                  \
		return std::unexpected(checked.error());                                                                       \
	}
// NOLINTEND(cppcoreguidelines-macro-usage,bugprone-macro-parentheses)

namespace anpcx
{
	/**
	 * @brief A value, or the Error that stopped it.
	 */
	template <class T = void> using Result = std::expected<T, Error>;

	/**
	 * @brief Makes the failing side of a Result.
	 *
	 * @param message What to tell the user.
	 * @param kind Which exit code.
	 * @return The error.
	 */
	[[nodiscard]] inline std::unexpected<Error> Fail(std::string message, ErrorKind kind = ErrorKind::Environment)
	{
		return std::unexpected(Error{ .message = std::move(message), .kind = kind });
	}

	/**
	 * @brief Makes the failing side of a Result for a failure that programs tell apart.
	 *
	 * @param error What happened.
	 * @return The error.
	 */
	[[nodiscard]] inline std::unexpected<Error> Fail(Error error)
	{
		return std::unexpected(std::move(error));
	}
}
