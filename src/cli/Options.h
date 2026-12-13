#pragma once

#include <build/Request.h>

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief How a command prints its result.
	 */
	enum class OutputFormat : std::uint8_t
	{
		Text,
		Json
	};

	/**
	 * @brief Whether `add` and `remove` install what they changed.
	 */
	enum class SyncPolicy : std::uint8_t
	{
		AfterEdit,
		None
	};

	/**
	 * @brief A parsed command line.
	 */
	struct Options
	{
		std::vector<std::string> words;       /**< the command and its operands */
		std::vector<std::string> packages;    /**< --with */
		std::vector<std::string> passthrough; /**< after "--" */
		BuildOptions build;
		OutputFormat format{ OutputFormat::Text };
		SyncPolicy sync{ SyncPolicy::AfterEdit };
	};

	/**
	 * @brief Parses the command line.
	 *
	 * @param arguments The arguments without the program name.
	 * @return The options, or a usage error.
	 */
	[[nodiscard]] Result<Options> ParseOptions(std::span<const std::string> arguments);
}
