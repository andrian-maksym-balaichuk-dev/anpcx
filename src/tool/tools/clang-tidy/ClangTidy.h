#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief clang-tidy, run as it is.
	 */
	struct ClangTidyTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "clang-tidy" };
			auto entry = DescribeTool("clang-tidy", "clang-tidy", Executables, AnyHost);
			entry.database = "-p=";
			return entry;
		}
	};
}
