#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Doxygen, run as it is.
	 */
	struct DoxygenTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "doxygen" };
			auto entry = DescribeTool("doxygen", "Doxygen", Executables, AnyHost);
			entry.isRunInRoot = true;
			return entry;
		}
	};
}
