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
			return DescribeTool("clangd", "clangd", Executables, AnyHost);
		}
	};
}
