#pragma once

#include <tool/Tool.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Cppcheck, run as it is.
	 */
	struct CppcheckTool
	{
		/**
		 * @copydoc ToolEntry::descriptor
		 */
		[[nodiscard]] static consteval ToolEntry Entry()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "cppcheck" };
			auto entry = DescribeTool("cppcheck", "Cppcheck", Executables, AnyHost);
			entry.database = "--project=";
			return entry;
		}
	};
}
