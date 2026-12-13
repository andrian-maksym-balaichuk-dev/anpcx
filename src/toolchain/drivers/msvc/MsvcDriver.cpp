#include <toolchain/drivers/msvc/MsvcDriver.h>

#include <core/Text.h>

#include <nlohmann/json.hpp>

#include <cassert>
#include <utility>

namespace anpcx
{
	namespace
	{
		// What CMake passes for each build type. -Z7 keeps debug information in the object, where caches can follow it.
		std::vector<std::string> RuntimeFlags(const BuildType type)
		{
			switch (type)
			{
			case BuildType::Default: return { "-MD", "-Z7" };
			case BuildType::Debug: return { "-MDd", "-Od", "-Z7" };
			case BuildType::Release: return { "-MD", "-O2", "-DNDEBUG" };
			case BuildType::RelWithDebInfo: return { "-MD", "-O2", "-Z7", "-DNDEBUG" };
			case BuildType::MinSizeRel: return { "-MD", "-O1", "-DNDEBUG" };
			default: assert(false); return {};
			}
		}

		std::vector<std::string> Common(const CompileRequest& request)
		{
			const auto isC = request.language == Language::C;
			// C++23 has no stable switch of its own yet; `latest` is the one that includes it.
			std::string standard{ "-std:c17" };
			if (!isC)
			{
				standard = (std::to_underlying(request.standard) > std::to_underlying(CppStandard::Cpp20)) ?
				    std::string{ "-std:c++latest" } :
				    "-std:c++" + std::to_string(std::to_underlying(request.standard));
			}
			std::vector<std::string> command{ request.compiler.string(), "-nologo", standard };
			if (!isC)
			{
				// Without the second, cl reports C++98 in __cplusplus whatever the standard.
				command.insert(command.end(), { "-EHsc", "-Zc:__cplusplus" });
			}
			const auto runtime = RuntimeFlags(request.buildType);
			command.insert(command.end(), runtime.begin(), runtime.end());
			for (const auto& flag : request.compileFlags) { command.emplace_back((flag == "-isystem") ? "-I" : flag); }
			return command;
		}

		void AppendLinkFlags(std::vector<std::string>& command, const std::vector<std::string>& flags)
		{
			for (std::size_t i{ 0 }; i < flags.size(); ++i)
			{
				std::string flag{ flags[i] };
				if (((flag == "-L") || (flag == "-l")) && (i + 1 < flags.size()))
				{
					flag += flags[++i];
				}
				if (flag.starts_with("-L"))
				{
					command.push_back("-LIBPATH:" + flag.substr(2));
				}
				else if (flag.starts_with("-l"))
				{
					command.push_back(flag.substr(2) + ".lib");
				}
				else if (!flag.starts_with("-Wl,-rpath")) // Windows has no run path
				{
					command.push_back(flag);
				}
			}
		}
	}

	std::vector<std::string> ClCommand(const CompileRequest& request)
	{
		auto command = Common(request);
		command.insert(command.end(), { "-c", request.source.string() });
		if (!request.output.empty())
		{
			command.push_back("-Fo" + request.output.string()); // ccache reads only the joined form
		}
		return command;
	}

	std::vector<std::string> ClLink(const CompileRequest& request)
	{
		auto command = Common(request);
		command.push_back(request.source.string());
		if (!request.output.empty())
		{
			command.insert(command.end(), { "-Fe:", request.output.string() });
		}
		// The debugger looks for the symbols beside the program, not in the directory it was linked in.
		command.insert(command.end(), { "-link", "-INCREMENTAL:NO", "-PDBALTPATH:%_PDB%" });
		AppendLinkFlags(command, request.linkFlags);
		return command;
	}

	std::vector<std::string> ParseSourceDependencies(const std::string_view text)
	{
		const auto parsed = nlohmann::json::parse(text, nullptr, false);
		const auto data = parsed.is_object() ? parsed.find("Data") : parsed.end();
		if (!parsed.is_object() || (data == parsed.end()) || !data->is_object())
		{
			return {};
		}
		std::vector<std::string> files;
		if (const auto source = data->find("Source"); (source != data->end()) && source->is_string())
		{
			files.push_back(source->get<std::string>());
		}
		if (const auto includes = data->find("Includes"); (includes != data->end()) && includes->is_array())
		{
			for (const auto& include : *includes)
			{
				if (include.is_string())
				{
					files.push_back(include.get<std::string>());
				}
			}
		}
		return files;
	}

	std::vector<std::string> ParseShowIncludes(const std::string_view text)
	{
		constexpr std::string_view Prefix{ "Note: including file:" };
		std::vector<std::string> files;
		for (const auto line : SplitLines(text))
		{
			if (line.starts_with(Prefix))
			{
				files.emplace_back(Trim(line.substr(Prefix.size()))); // indented by depth; CRLF on Windows
			}
		}
		return files;
	}
}
