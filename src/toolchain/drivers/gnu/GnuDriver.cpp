#include <toolchain/drivers/gnu/GnuDriver.h>

#include <algorithm>
#include <cassert>
#include <utility>

namespace anpcx
{
	namespace
	{
		// What CMake passes for each build type; without one, debug information only.
		std::vector<std::string> OptimizationFlags(const BuildType type)
		{
			switch (type)
			{
			case BuildType::Default:
			case BuildType::Debug: return { "-g" };
			case BuildType::Release: return { "-O3", "-DNDEBUG" };
			case BuildType::RelWithDebInfo: return { "-O2", "-g", "-DNDEBUG" };
			case BuildType::MinSizeRel: return { "-Os", "-DNDEBUG" };
			default: assert(false); return {};
			}
		}
	}

	namespace
	{
		// The compiler, the standard and what both steps must agree on.
		std::vector<std::string> Common(const CompileRequest& request)
		{
			const auto standard = (request.language == Language::C) ?
			    std::string{ "c17" } :
			    "c++" + std::to_string(std::to_underlying(request.standard));
			std::vector<std::string> command{ request.compiler.string(), "-std=" + standard };
			const auto optimization = OptimizationFlags(request.buildType);
			command.insert(command.end(), optimization.begin(), optimization.end());
			command.insert(command.end(), request.compileFlags.begin(), request.compileFlags.end());
			return command;
		}

		void AppendOutput(std::vector<std::string>& command, const std::filesystem::path& output)
		{
			if (!output.empty())
			{
				command.insert(command.end(), { "-o", output.string() });
			}
		}
	}

	std::vector<std::string> GnuCompile(const CompileRequest& request)
	{
		auto command = Common(request);
		command.insert(command.end(), { "-c", request.source.string() });
		AppendOutput(command, request.output);
		if (!request.dependencyFile.empty())
		{
			command.insert(command.end(), { "-MD", "-MF", request.dependencyFile.string() });
		}
		return command;
	}

	std::vector<std::string> GnuLink(const CompileRequest& request)
	{
		auto command = Common(request);
		command.push_back(request.source.string());
		command.insert(command.end(), request.linkFlags.begin(), request.linkFlags.end());
		AppendOutput(command, request.output);
		if (!request.dependencyFile.empty())
		{
			command.emplace_back("-Wl,-t"); // GNU ld, gold, lld, mold and Apple's ld all know it
		}
		return command;
	}

	std::vector<std::string> NvccCompile(const CompileRequest& request)
	{
		return GnuCompile(request);
	}

	std::vector<std::string> NvccLink(const CompileRequest& request)
	{
		auto command = GnuLink(request);
		// nvcc does not read -Wl,.
		const auto trace = std::ranges::find(command, "-Wl,-t");
		if (trace != command.end())
		{
			*trace = "-Xlinker";
			command.insert(trace + 1, "-t");
		}
		return command;
	}
}
