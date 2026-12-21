#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief LLDB, run as it is.
	 */
	struct LldbTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "lldb" };
			return DescribeTool("lldb", "LLDB", Executables, AnyHost);
		}
	};
}
