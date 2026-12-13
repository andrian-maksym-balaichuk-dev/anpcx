#pragma once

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
}
