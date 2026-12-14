#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief What one compilation and link read, as far as the tools said.
	 */
	struct BinaryInputs
	{
		std::filesystem::path source;
		std::vector<std::string> headers; /**< from the compiler; empty when it named none */
		std::vector<std::string> systemDirectories; /**< what the compiler searches by itself */
		std::vector<std::string> compileFlags;
		std::vector<std::string> linkFlags;
		std::string linkTrace;                     /**< the linker's list of the files it read; may be empty */
		std::filesystem::file_time_type startedAt; /**< before the compiler read anything */
	};

	/**
	 * @brief Records the inputs of a binary.
	 *
	 * @param inputs What was read.
	 * @return The record; empty when the inputs are not all known, so the binary must not be reused.
	 */
	[[nodiscard]] std::optional<std::string> RecordInputs(const BinaryInputs& inputs);

	/**
	 * @brief Asks whether a new compilation would read the same.
	 *
	 * @param record What RecordInputs returned; a damaged one counts as changed.
	 * @return True when every file is unchanged and no new file would be found before one of them.
	 */
	[[nodiscard]] bool AreInputsUnchanged(std::string_view record);
}
