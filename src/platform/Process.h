#pragma once

#include <core/Result.h>
#include <platform/Environment.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Where a child's stdout goes.
	 */
	enum class OutputRouting : std::uint8_t
	{
		Inherit,
		Stderr
	};

	/**
	 * @brief A program to run; no shell takes part.
	 */
	struct Command
	{
		std::vector<std::string> arguments;
		Environment environment;         /**< added to the inherited environment */
		std::string* capture{ nullptr }; /**< receives stdout; must outlive Run */
		bool areErrorsCaptured{ false }; /**< stderr goes to `capture` as well */
		OutputRouting output{ OutputRouting::Inherit };
		std::filesystem::path input;     /**< read as the child's stdin; empty to inherit */
		std::filesystem::path directory; /**< the child's working directory; empty to inherit */
	};

	/**
	 * @brief Executes an external process and waits for it.
	 *
	 * @param command Command to execute.
	 * @return The exit code, or 128+N when signal N killed the process; an error if execution cannot start.
	 */
	[[nodiscard]] Result<int> Run(const Command& command);

	/**
	 * @brief Finds an executable, searching PATH unless the name has a slash.
	 *
	 * @param program Name or path.
	 * @return The path of a file that exists and may be executed, or empty.
	 */
	[[nodiscard]] std::optional<std::filesystem::path> Which(std::string_view program);

	/**
	 * @brief The memory of this machine.
	 *
	 * @return Kibibytes; zero when unknown.
	 */
	[[nodiscard]] long PhysicalMemoryKib();

	/**
	 * @brief Peak resident set of the largest child process waited for so far.
	 *
	 * @return Kibibytes.
	 */
	[[nodiscard]] long PeakChildMemoryKib();
}
