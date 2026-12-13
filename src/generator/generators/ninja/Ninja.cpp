#include <generator/generators/ninja/Ninja.h>

#include <generator/generators/ninja/NinjaLog.h>

#include <utility>

namespace anpcx
{
	std::vector<std::string> NinjaGenerator::Command(const ExecuteRequest& request)
	{
		std::vector<std::string> command{ request.program, "-C", request.directory.string() };
		if (request.jobs != Jobs::Automatic)
		{
			command.insert(command.end(), { "-j", std::to_string(std::to_underlying(request.jobs)) });
		}
		if (!request.target.empty())
		{
			command.push_back(request.target);
		}
		return command;
	}

	std::vector<Step> NinjaGenerator::Steps(const std::string_view before, const std::string_view after)
	{
		return NewNinjaSteps(before, after);
	}

	std::vector<std::string> NinjaMultiGenerator::Command(const ExecuteRequest& request)
	{
		auto command = NinjaGenerator::Command(request);
		// CMake writes one build file for each configuration.
		if (!request.configuration.empty())
		{
			command.insert(command.begin() + 1, { "-f", "build-" + request.configuration + ".ninja" });
		}
		return command;
	}

	std::vector<Step> NinjaMultiGenerator::Steps(const std::string_view before, const std::string_view after)
	{
		return NewNinjaSteps(before, after);
	}
}
