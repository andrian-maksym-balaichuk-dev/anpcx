#include <workspace/Import.h>

#include <platform/FileSystem.h>

#include <algorithm>
#include <array>
#include <regex>
#include <set>
#include <string_view>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::array<std::string_view, 4> SourceExtensions{ ".c", ".cc", ".cpp", ".cxx" };
		constexpr std::array<std::string_view, 4> HeaderExtensions{ ".h", ".hh", ".hpp", ".hxx" };
		constexpr std::array<std::string_view, 9> SkippedDirectories{ "build", "out",         "test",
			                                                          "tests", "example",     "examples",
			                                                          "bench", "third_party", "vendor" };

		bool IsSkipped(const fs::path& directory)
		{
			const auto name = directory.filename().string();
			std::error_code error;
			return name.starts_with('.') || std::ranges::contains(SkippedDirectories, name) ||
			    fs::exists(directory / "CMakeCache.txt", error);
		}

		// The directory, relative to the root, that makes `#include <name>` find one of the headers.
		void AddIncludeDirectory(const std::string& name, const std::set<std::string>& headers, std::set<std::string>& into)
		{
			for (const auto& header : headers)
			{
				if (header == name)
				{
					into.insert(".");
					return;
				}
				if (header.ends_with('/' + name))
				{
					into.insert(header.substr(0, header.size() - name.size() - 1));
					return;
				}
			}
		}
	}

	Result<SourceLayout> ScanSources(const fs::path& root)
	{
		std::set<std::string> sources;
		std::set<std::string> headers;
		std::error_code error;
		SourceLayout layout;
		for (fs::recursive_directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
		{
			if (it->is_directory(error))
			{
				if (IsSkipped(it->path()))
				{
					layout.isSrcPartial |= it->path().lexically_relative(root).generic_string().starts_with("src/");
					it.disable_recursion_pending();
				}
				continue;
			}
			const auto extension = it->path().extension().string();
			const auto relative = it->path().lexically_relative(root).generic_string();
			if (std::ranges::contains(SourceExtensions, extension))
			{
				sources.insert(relative);
			}
			else if (std::ranges::contains(HeaderExtensions, extension))
			{
				headers.insert(relative);
			}
		}
		if (error)
		{
			return Fail("cannot read " + root.string() + ": " + error.message());
		}

		// shortcut: text matching, not a preprocessor; a main() inside a block comment or #if 0 counts too
		static const std::regex mainPattern{ R"((^|\n)[ \t]*(int|auto)\s+main\s*\()" };
		static const std::regex includePattern{ R"(#[ \t]*include[ \t]*(["<])([^">\n]+)[">])" };
		std::set<std::string> include;
		auto files = sources;
		files.insert(headers.begin(), headers.end());
		for (const auto& file : files)
		{
			const auto text = ReadFile(root / file).value_or("");
			if (sources.contains(file) && std::regex_search(text, mainPattern))
			{
				layout.mains.push_back(file);
			}
			for (std::sregex_iterator it{ text.begin(), text.end(), includePattern }, end; it != end; ++it)
			{
				const auto name = (*it)[2].str();
				const auto isBeside = ((*it)[1] == "\"") && fs::exists((root / file).parent_path() / name, error);
				if (!isBeside)
				{
					AddIncludeDirectory(name, headers, include);
				}
			}
		}
		layout.sources.assign(sources.begin(), sources.end());
		layout.include.assign(include.begin(), include.end());
		return layout;
	}
}
