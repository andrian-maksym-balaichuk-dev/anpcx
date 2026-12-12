#pragma once

#include <anpcx/build/Project.h>

#include <span>
#include <string>
#include <vector>

namespace anpcx
{
	struct Options
	{
		std::vector<std::string> words;       // the command and its operands
		std::vector<std::string> packages;    // --with
		std::vector<std::string> passthrough; // after "--"
		BuildOptions build;
		bool isJson{ false };
	};

	// `arguments` excludes the program name.
	[[nodiscard]] Result<Options> ParseOptions(std::span<const std::string> arguments);
}
