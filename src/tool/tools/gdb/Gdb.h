#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief GDB, run as it is.
	 */
	struct GdbTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "gdb" };
			return DescribeTool("gdb", "GDB", Executables, AnyHost);
		}
	};
}
