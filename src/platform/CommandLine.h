#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Joins arguments into the one string a Windows process receives, so that the Microsoft C
	 *        runtime splits it back into the same arguments. No shell reads it.
	 *
	 * @param arguments The argument vector.
	 * @return The command line.
	 */
	[[nodiscard]] inline std::string WindowsCommandLine(const std::vector<std::string>& arguments)
	{
		std::string line;
		for (const std::string_view argument : arguments)
		{
			if (!line.empty())
			{
				line += ' ';
			}
			if (!argument.empty() && (argument.find_first_of(" \t\n\v\"") == std::string_view::npos))
			{
				line += argument;
				continue;
			}
			line += '"';
			std::size_t backslashes{ 0 };
			for (const auto character : argument)
			{
				if (character == '\\')
				{
					++backslashes;
					continue;
				}
				// Backslashes are literal unless a quote follows them.
				line.append((character == '"') ? (2 * backslashes) + 1 : backslashes, '\\');
				backslashes = 0;
				line += character;
			}
			line.append(2 * backslashes, '\\');
			line += '"';
		}
		return line;
	}

	/**
	 * @brief The line for `cmd.exe` that runs a batch file. cmd.exe reads arguments differently from a program, so
	 *        what it cannot be given unchanged is refused: `%` and line breaks everywhere, `"` in arguments, and lines
	 *        over its limit.
	 *
	 * @param script The batch file.
	 * @param arguments What it is given, without its name.
	 * @return The command line, empty when it cannot be written safely.
	 */
	[[nodiscard]] inline std::optional<std::string>
	    BatchCommandLine(const std::string_view script, const std::span<const std::string> arguments)
	{
		constexpr std::size_t CommandProcessorLimit{ 8191 };
		constexpr std::string_view Unsafe{ "%\r\n\"\0", 5 };
		if (script.find_first_of(Unsafe) != std::string_view::npos)
		{
			return std::nullopt;
		}
		// /s takes off the outer quotes and leaves the rest as written; inside quotes & | < > ^ are ordinary.
		auto line = std::string{ "cmd.exe /d /s /v:off /c \"\"" } + std::string{ script } + '"';
		for (const std::string_view argument : arguments)
		{
			if (argument.find_first_of(Unsafe) != std::string_view::npos)
			{
				return std::nullopt;
			}
			// For the program the script passes this on to, backslashes before the closing quote are doubled.
			const auto kept = argument.find_last_not_of('\\');
			const auto trailing = argument.size() - ((kept == std::string_view::npos) ? 0 : kept + 1);
			line += " \"";
			line += argument;
			line.append(trailing, '\\');
			line += '"';
		}
		line += '"';
		if (line.size() > CommandProcessorLimit)
		{
			return std::nullopt;
		}
		return line;
	}
}
