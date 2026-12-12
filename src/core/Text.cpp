#include <anpcx/core/Text.h>

namespace anpcx
{
	std::string_view Trim(const std::string_view text)
	{
		const auto first = text.find_first_not_of(" \t\r");
		if (first == std::string_view::npos)
		{
			return {};
		}
		return text.substr(first, text.find_last_not_of(" \t\r") - first + 1);
	}

	std::vector<std::string_view> SplitLines(std::string_view text)
	{
		std::vector<std::string_view> lines;
		while (!text.empty())
		{
			const auto end = text.find('\n');
			lines.push_back(text.substr(0, end));
			if (end == std::string_view::npos)
			{
				break;
			}
			text.remove_prefix(end + 1);
		}
		return lines;
	}
}
