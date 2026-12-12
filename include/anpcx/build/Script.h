#pragma once

#include <anpcx/build/Project.h>

#include <filesystem>
#include <string>
#include <vector>

namespace anpcx
{
	struct Script
	{
		std::filesystem::path binary;
		bool isCompiled{ false }; // false when the cached binary was still valid
	};

	// Compiles one C or C++ file without CMake; packages come from its metadata and `--with`.
	[[nodiscard]] Result<Script>
	BuildScript(const std::filesystem::path& file, const std::vector<std::string>& packages, const BuildOptions& options);
}
