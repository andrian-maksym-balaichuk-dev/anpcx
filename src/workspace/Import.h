#pragma once

#include <core/Result.h>

#include <filesystem>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Where the C and C++ files of a directory without build files are; paths are relative to it.
	 */
	struct SourceLayout
	{
		std::vector<std::string> sources;
		std::vector<std::string> include; /**< directories the #include lines need */
		std::vector<std::string> mains;   /**< the sources that define main() */
		bool isSrcPartial{ false }; /**< a directory under src/ was left out, so src/ cannot stand for the sources */
	};

	/**
	 * @brief Finds the sources of an existing program. Changes nothing. Hidden, build, test, example and third-party
	 *        directories are left out.
	 *
	 * @param root The directory.
	 * @return The layout, sorted; empty when there are no sources.
	 */
	[[nodiscard]] Result<SourceLayout> ScanSources(const std::filesystem::path& root);
}
