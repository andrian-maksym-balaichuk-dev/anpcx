#include <toolchain/drivers/gnu/GnuDriver.h>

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

	std::vector<std::string> GnuCommand(const CompileRequest& request)
	{
		const auto standard = (request.language == Language::C) ? std::string{ "c17" } :
		                                                          "c++" + std::to_string(std::to_underlying(request.standard));
		std::vector<std::string> command{ request.compiler.string(), "-std=" + standard };
		const auto optimization = OptimizationFlags(request.buildType);
		command.insert(command.end(), optimization.begin(), optimization.end());
		command.insert(command.end(), request.compileFlags.begin(), request.compileFlags.end());
		command.push_back(request.source.string());
		command.insert(command.end(), request.linkFlags.begin(), request.linkFlags.end());
		if (!request.output.empty())
		{
			command.insert(command.end(), { "-o", request.output.string() });
		}
		if (!request.dependencyFile.empty())
		{
			command.insert(command.end(), { "-MD", "-MF", request.dependencyFile.string() });
		}
		return command;
	}
}
