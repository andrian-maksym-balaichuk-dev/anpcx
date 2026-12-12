#include <generator/generators/ninja/NinjaLog.h>

#include <core/Text.h>

#include <array>
#include <charconv>
#include <set>

namespace anpcx
{
	namespace
	{
		long ToNumber(const std::string_view text)
		{
			auto number = 0L;
			// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): from_chars takes a pointer range
			std::from_chars(text.data(), text.data() + text.size(), number);
			return number;
		}

		// A line is: start, end, mtime, output, command hash; tab separated.
		std::array<std::string_view, 4> SplitFields(std::string_view line)
		{
			std::array<std::string_view, 4> fields{};
			for (auto& field : fields)
			{
				const auto tab = line.find('\t');
				field = line.substr(0, tab);
				line.remove_prefix((tab == std::string_view::npos) ? line.size() : tab + 1);
			}
			return fields;
		}
	}

	std::vector<Step> NewNinjaSteps(const std::string_view before, const std::string_view after)
	{
		if (before == after)
		{
			return {};
		}
		const auto old = SplitLines(before);
		const std::set<std::string_view> seen{ old.begin(), old.end() };
		std::vector<Step> steps;
		for (const auto line : SplitLines(after))
		{
			if (line.empty() || line.starts_with('#') || seen.contains(line))
			{
				continue;
			}
			const auto [start, end, time, output] = SplitFields(line);
			if (!output.empty())
			{
				steps.push_back(
				    { .output = std::string{ output }, .duration = std::chrono::milliseconds{ ToNumber(end) - ToNumber(start) } });
			}
		}
		return steps;
	}
}
