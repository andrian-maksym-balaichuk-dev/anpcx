#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief clang-format, run as it is.
	 */
	struct ClangFormatTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "clang-format" };
			return DescribeTool("clang-format", "clang-format", Executables, AnyHost);
		}
	};
}
