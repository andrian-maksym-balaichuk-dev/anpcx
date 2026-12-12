#pragma once

#include <anpcx/core/Error.h>

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	using Environment = std::map<std::string, std::string>;

	struct Command
	{
		std::vector<std::string> arguments;
		Environment environment;         // added to the inherited environment
		std::string* capture{ nullptr }; // receives stdout; must outlive Run
		bool isStdoutToStderr{ false };
	};

	// Runs without a shell. Returns the exit code, or 128+N when signal N killed the process.
	[[nodiscard]] Result<int> Run(const Command& command);

	[[nodiscard]] std::optional<std::filesystem::path> Which(std::string_view program);

	// Empty when unset.
	[[nodiscard]] std::string GetEnvironment(const std::string& name);

	// Inherited variables whose name starts with `prefix`.
	[[nodiscard]] Environment EnvironmentWithPrefix(std::string_view prefix);

	// Peak resident set of the largest child process waited for so far.
	[[nodiscard]] long PeakChildMemoryKib();
}
