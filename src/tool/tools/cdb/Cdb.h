#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief CDB, run as it is.
	 */
	struct CdbTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "cdb" };
			return DescribeTool("cdb", "CDB", Executables, WindowsOnly);
		}
	};
}
