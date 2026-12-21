#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief clangd, run as it is.
	 */
	struct ClangdTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "clangd" };
			auto entry = DescribeTool("clangd", "clangd", Executables, AnyHost);
			entry.database = "--compile-commands-dir=";
			return entry;
		}
	};
}
