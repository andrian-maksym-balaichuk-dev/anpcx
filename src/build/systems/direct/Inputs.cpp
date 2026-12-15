#include <build/systems/direct/Inputs.h>

#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <set>
#include <span>


namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;
		using Words = std::vector<std::string>;

		void AppendPathList(Words& directories, const std::string& variable)
		{
			const auto list = GetEnvironment(variable);
			const auto separator = (CurrentHost() == HostOS::Windows) ? ';' : ':';
			for (std::size_t start{ 0 }; start < list.size();)
			{
				const auto end = std::min(list.find(separator, start), list.size());
				if (end > start)
				{
					directories.push_back(list.substr(start, end - start));
				}
				start = end + 1;
			}
		}

		// The values of options that take one, joined to the option or as the next word.
		Words ValuesOf(const Words& arguments, const std::span<const std::string_view> options)
		{
			Words values;
			for (std::size_t i{ 0 }; i < arguments.size(); ++i)
			{
				for (const auto option : options)
				{
					if (!arguments[i].starts_with(option))
					{
						continue;
					}
					if (arguments[i].size() > option.size())
					{
						values.push_back(arguments[i].substr(option.size()));
					}
					else if (i + 1 < arguments.size())
					{
						values.push_back(arguments[++i]);
					}
					break;
				}
			}
			return values;
		}

		bool HidesProbe(const std::string_view text)
		{
			return std::ranges::any_of(SplitLines(text), [](const std::string_view line) {
				return line.contains("__has_include") && (line.contains("define") || line.ends_with('\\'));
			});
		}

		// Adds the names a file asks `__has_include` about. Wrappers such as FMT_HAS_INCLUDE are read as well.
		// False when one of the project's own probes takes its name from a macro, so it cannot be followed.
		bool AppendProbes(Words& probes, const std::string_view text, const bool isOwn)
		{
			// Aliases and line splices can hide the name of a probe from a textual scan.
			if (isOwn && HidesProbe(text))
			{
				return false;
			}
			for (std::size_t at{ 0 }; (at = text.find('(', at)) != std::string_view::npos; ++at)
			{
				auto before = text.substr(0, at);
				before = before.substr(0, before.find_last_not_of(" \t") + 1);
				if (before.ends_with("_next") || before.ends_with("_NEXT"))
				{
					before.remove_suffix(5);
				}
				if (before.ends_with("__"))
				{
					before.remove_suffix(2);
				}
				if (!before.ends_with("has_include") && !before.ends_with("HAS_INCLUDE"))
				{
					continue;
				}
				const auto start = text.find_first_not_of(" \t", at + 1);
				const auto open = (start == std::string_view::npos) ? '\0' : text[start];
				if ((open != '<') && (open != '"'))
				{
					if (isOwn)
					{
						return false;
					}
					continue;
				}
				const auto end = text.find((open == '<') ? '>' : '"', start + 1);
				if (end != std::string_view::npos)
				{
					probes.emplace_back(text.substr(start + 1, end - start - 1));
				}
			}
			return true;
		}

		// The compiler's own directories are large, so they are not searched by name: a header new in one of them
		// changes the time of a folder there. Stamps the folders in which one of `headers` could appear.
		void RecordSystemFolders(Json& files, const Words& systemDirectories, const Words& headers)
		{
			std::set<fs::path> below{ fs::path{} };
			for (const auto& header : headers)
			{
				const fs::path path{ header };
				if (path.is_relative())
				{
					below.insert(path.parent_path()); // only asked about
					continue;
				}
				for (const auto& directory : systemDirectories)
				{
					if (header.starts_with(directory))
					{
						below.insert(path.lexically_relative(directory).parent_path());
					}
				}
			}
			for (const auto& directory : systemDirectories)
			{
				for (auto folder : below)
				{
					// A missing folder can only be made in the deepest one that exists.
					std::error_code error;
					while (!folder.empty() && !fs::is_directory(fs::path{ directory } / folder, error))
					{
						folder = folder.parent_path();
					}
					const auto path = folder.empty() ? directory : (fs::path{ directory } / folder).string();
					files[path] = ChangeStamp(path);
				}
			}
		}

		// Splits what cl reads from CL and _CL_. False when its quoting cannot be followed.
		bool AppendClWords(Words& flags, const std::string_view value)
		{
			std::string word;
			auto quoted = false;
			for (const auto c : value)
			{
				if (c == '"')
				{
					if (word.ends_with('\\'))
					{
						return false;
					}
					quoted = !quoted;
				}
				else if (!quoted && ((c == ' ') || (c == '\t')))
				{
					if (!word.empty())
					{
						flags.push_back(word);
						word.clear();
					}
				}
				else
				{
					word += c;
				}
			}
			if (quoted)
			{
				return false;
			}
			flags.push_back(std::move(word));
			return true;
		}

		// Where an include may be looked up before the place it was found in.
		std::optional<Words> IncludeDirectories(const BinaryInputs& inputs)
		{
			// The last three are cl's and clang-cl's spellings.
			constexpr std::array<std::string_view, 7> Options{ "-isystem",    "-iquote",     "-idirafter", "-I",
				                                               "-external:I", "/external:I", "/I" };
			auto flags = inputs.compileFlags;
			if (CurrentHost() == HostOS::Windows)
			{
				for (const auto* const variable : { "CL", "_CL_" })
				{
					if (!AppendClWords(flags, GetEnvironment(variable)))
					{
						return std::nullopt;
					}
				}
				Words included;
				AppendPathList(included, "INCLUDE");
				for (const auto& directory : included) { flags.push_back("-I" + directory); }
			}
			// Response files may introduce further search paths or forced includes.
			const auto response = [](const std::string& flag) { return flag.starts_with('@'); };
			if (std::ranges::any_of(flags, response) || std::ranges::any_of(inputs.linkFlags, response))
			{
				return std::nullopt;
			}
			auto directories = ValuesOf(flags, Options);
			directories.push_back(inputs.source.parent_path().string());
			for (const auto* const variable : { "CPATH", "C_INCLUDE_PATH", "CPLUS_INCLUDE_PATH" })
			{
				AppendPathList(directories, variable);
			}
			// A header looks beside itself first.
			const auto given = directories;
			for (const auto& header : inputs.headers)
			{
				if (std::ranges::any_of(given, [&](const auto& directory) { return header.starts_with(directory); }))
				{
					directories.push_back(fs::path{ header }.parent_path().string());
				}
			}
			if (CurrentHost() != HostOS::Windows)
			{
				directories.emplace_back("/usr/local/include");
			}
			std::ranges::sort(directories);
			directories.erase(std::ranges::unique(directories).begin(), directories.end());
			return directories;
		}

		// cl reports names in lower case.
		std::string Folded(const std::string_view name)
		{
			std::string folded{ name };
			if (CurrentHost() == HostOS::Windows)
			{
				std::ranges::transform(folded, folded.begin(), [](const unsigned char c) {
					return static_cast<char>(std::tolower(c));
				});
			}
			return folded;
		}

		// The files in `directories` that an include of one of `headers` could mean. Any tail of a header's path may be
		// what the source wrote.
		Json Candidates(const Words& directories, const Words& headers)
		{
			std::set<std::string> found;
			// A header's own place needs no second look: its stamp is checked before this.
			const std::set<std::string_view> read{ headers.begin(), headers.end() };
			for (const auto& directory : directories)
			{
				std::set<std::string, std::less<>> names;
				std::error_code error;
				for (fs::directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
				{
					names.insert(Folded(it->path().filename().string()));
				}
				for (const auto& header : headers)
				{
					for (std::string_view tail{ header }; !names.empty() && !tail.empty();)
					{
						const auto slash = tail.find_first_of("/\\");
						if (names.contains(Folded(tail.substr(0, slash))))
						{
							auto path = (fs::path{ directory } / tail).string();
							if (read.contains(path) || fs::is_regular_file(path, error))
							{
								found.insert(std::move(path));
							}
						}
						tail = (slash == std::string_view::npos) ? std::string_view{} : tail.substr(slash + 1);
					}
				}
			}
			return found;
		}

		// Every file `-l` may stand for, there or not: one that appears earlier on the path wins.
		void RecordLibraries(Json& files, const Words& linkFlags)
		{
			// The longer spellings first: they begin like the short one.
			constexpr std::array<std::string_view, 3> DirectoryOptions{ "-LIBPATH:", "/LIBPATH:", "-L" };
			constexpr std::array<std::string_view, 1> NameOption{ "-l" };
			auto directories = ValuesOf(linkFlags, DirectoryOptions);
			AppendPathList(directories, "LIBRARY_PATH");
			AppendPathList(directories, "LIB");
			Words wanted;
			for (const auto& name : ValuesOf(linkFlags, NameOption))
			{
				wanted.insert(wanted.end(), { "lib" + name + ".dylib", "lib" + name + ".tbd", "lib" + name + ".so", "lib" + name + ".a", name + ".lib" });
			}
			// cl names a library by its file, and finds it on the same path.
			for (const auto& argument : linkFlags)
			{
				if (argument.ends_with(".lib") && !argument.starts_with('-') && !fs::path{ argument }.has_parent_path())
				{
					wanted.push_back(argument);
				}
			}
			for (const auto& directory : directories)
			{
				for (const auto& file : wanted)
				{
					const auto path = fs::absolute(fs::path{ directory } / file).string();
					files[path] = ChangeStamp(path);
				}
			}
			std::error_code error;
			for (const auto& argument : linkFlags)
			{
				if (fs::is_regular_file(argument, error))
				{
					const auto path = fs::absolute(argument).string();
					files[path] = ChangeStamp(path);
				}
			}
		}

		// Linkers print "file", "archive(member)" or "(archive)member".
		void RecordTrace(Json& files, const std::string_view trace)
		{
			for (const auto raw : SplitLines(trace))
			{
				const auto line = Trim(raw);
				const auto open = line.find('(');
				const auto inner = (open == std::string_view::npos) ? std::string_view{} : line.substr(open + 1);
				for (const auto name : { line, line.substr(0, line.rfind('(')), inner.substr(0, inner.find(')')) })
				{
					std::error_code error;
					if (!name.empty() && fs::is_regular_file(name, error))
					{
						const auto path = fs::absolute(name).string();
						if (!files.contains(path)) // an archive is named once for each member
						{
							files[path] = ChangeStamp(path);
						}
					}
				}
			}
		}
	}

	std::optional<std::string> RecordInputs(const BinaryInputs& inputs)
	{
		if (inputs.headers.empty())
		{
			return std::nullopt;
		}
		auto headers = inputs.headers;
		headers.push_back(inputs.source.string()); // clang-cl does not name it
		Json files = Json::object();
		for (const auto& header : headers)
		{
			// A file that is gone, or was written while the compiler may have been reading it, says nothing.
			std::error_code error;
			const auto written = fs::last_write_time(header, error);
			if (error || (written >= inputs.startedAt))
			{
				return std::nullopt;
			}
			files[header] = ChangeStamp(header);
		}
		RecordLibraries(files, inputs.linkFlags);
		RecordTrace(files, inputs.linkTrace);
		auto search = IncludeDirectories(inputs);
		if (!search)
		{
			return std::nullopt;
		}
		auto& directories = *search;
		// What was only asked about is looked for like a header: appearing or vanishing changes what is found.
		const auto own = inputs.source.parent_path().string();
		auto wanted = headers;
		for (const auto& header : headers)
		{
			const auto isSystem = std::ranges::any_of(inputs.systemDirectories, [&](const auto& directory) {
				return header.starts_with(directory);
			});
			const auto probed = wanted.size();
			const auto text = ReadFile(header);
			if (!text || !AppendProbes(wanted, *text, header.starts_with(own)))
			{
				return std::nullopt;
			}
			if (!isSystem && (wanted.size() != probed))
			{
				directories.push_back(fs::path{ header }.parent_path().string()); // "x" is looked for beside the file
			}
		}
		std::ranges::sort(wanted);
		wanted.erase(std::ranges::unique(wanted).begin(), wanted.end());
		std::ranges::sort(directories);
		directories.erase(std::ranges::unique(directories).begin(), directories.end());
		RecordSystemFolders(files, inputs.systemDirectories, wanted);
		return Json{
			{ "files", files }, { "headers", wanted }, { "directories", directories }, { "candidates", Candidates(directories, wanted) }
		}.dump(-1, ' ', false, Json::error_handler_t::replace);
	}

	bool AreInputsUnchanged(const std::string_view record)
	try
	{
		const auto parsed = Json::parse(record);
		const auto isUnchanged = [](const auto& file) { return file.value() == Json(ChangeStamp(file.key())); };
		return std::ranges::all_of(parsed.at("files").items(), isUnchanged) &&
		    (parsed.at("candidates") == Candidates(parsed.at("directories").get<Words>(), parsed.at("headers").get<Words>()));
	}
	catch (const Json::exception&) // a damaged record is a cache miss
	{
		return false;
	}
}
