#include <anpcx/core/Makefile.h>

#include <anpcx/core/Text.h>

namespace anpcx
{
	namespace
	{
		// Splits on blanks and newlines; a backslash keeps a following space or '#', and joins lines.
		std::vector<std::string> SplitWords(const std::string_view text)
		{
			std::vector<std::string> words;
			std::string word;
			const auto finish = [&] {
				if (!word.empty())
				{
					words.push_back(word);
					word.clear();
				}
			};
			for (auto i = std::size_t{ 0 }; i < text.size(); ++i)
			{
				const auto c = text.at(i);
				const auto next = (i + 1 < text.size()) ? text.at(i + 1) : '\0';
				if ((c == '\\') && ((next == ' ') || (next == '#') || (next == '\\')))
				{
					word += next;
					++i;
				}
				else if (((c == '\\') && ((next == '\n') || (next == '\r'))) || (c == ' ') || (c == '\t') || (c == '\n') || (c == '\r'))
				{
					finish();
				}
				else
				{
					word += c;
				}
			}
			finish();
			return words;
		}

		// A logical line ends at a newline that no backslash continues.
		std::vector<std::string> LogicalLines(const std::string_view text)
		{
			std::vector<std::string> result;
			std::string current;
			for (const auto line : SplitLines(text))
			{
				const auto trimmed = Trim(line);
				const auto isContinued = trimmed.ends_with('\\');
				current += isContinued ? trimmed.substr(0, trimmed.size() - 1) : trimmed;
				current += ' ';
				if (!isContinued)
				{
					result.push_back(current);
					current.clear();
				}
			}
			return result;
		}
	}

	namespace
	{
		constexpr int MaxReferenceDepth{ 32 }; // stops self-referencing variables

		std::vector<std::string> Expand(const MakeVariables& raw, const std::string& name, int depth);

		std::string Join(const std::vector<std::string>& words)
		{
			std::string joined;
			for (const auto& word : words)
			{
				joined += joined.empty() ? "" : " ";
				joined += word;
			}
			return joined;
		}

		// A word that is one reference expands to many words; a reference inside a word stays in it.
		void ExpandWord(const MakeVariables& raw, std::string word, const int depth, std::vector<std::string>& out)
		{
			if (word.starts_with("$(") && (word.find(')') == word.size() - 1))
			{
				const auto values = Expand(raw, word.substr(2, word.size() - 3), depth + 1);
				out.insert(out.end(), values.begin(), values.end());
				return;
			}
			for (auto at = word.find("$("); at != std::string::npos; at = word.find("$(", at))
			{
				const auto close = word.find(')', at);
				if (close == std::string::npos)
				{
					break;
				}
				const auto value = Join(Expand(raw, word.substr(at + 2, close - at - 2), depth + 1));
				word.replace(at, close - at + 1, value);
				at += value.size();
			}
			if (!word.empty())
			{
				out.push_back(std::move(word));
			}
		}

		std::vector<std::string> Expand(const MakeVariables& raw, const std::string& name, const int depth)
		{
			std::vector<std::string> out;
			const auto found = raw.find(name);
			if ((found == raw.end()) || (depth > MaxReferenceDepth))
			{
				return out;
			}
			for (const auto& word : found->second) { ExpandWord(raw, word, depth, out); }
			return out;
		}
	}

	MakeVariables ParseMakeVariables(const std::string_view text, const MakeVariables& predefined)
	{
		auto raw = predefined;
		for (const auto& line : LogicalLines(text))
		{
			const auto equals = line.find('=');
			if (line.starts_with('#') || (equals == std::string::npos))
			{
				continue;
			}
			const auto name = std::string{ Trim(std::string_view{ line }.substr(0, equals)) };
			raw[name] = SplitWords(std::string_view{ line }.substr(equals + 1));
		}
		MakeVariables expanded;
		for (const auto& [name, words] : raw) { expanded[name] = Expand(raw, name, 0); }
		return expanded;
	}

	std::vector<std::string> ParseDependencyFile(const std::string_view text)
	{
		auto words = SplitWords(text);
		std::vector<std::string> prerequisites;
		auto isAfterTarget = false;
		for (auto& word : words)
		{
			if (isAfterTarget)
			{
				prerequisites.push_back(std::move(word));
			}
			else
			{
				isAfterTarget = word.ends_with(':');
			}
		}
		return prerequisites;
	}
}
