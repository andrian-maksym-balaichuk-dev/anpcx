#pragma once

#include <anpcx/build/Project.h>
#include <anpcx/core/NinjaLog.h>
#include <anpcx/system/FileSystem.h>

#include <optional>
#include <string>
#include <vector>

namespace anpcx
{
	struct CacheStatistics
	{
		long hits{ 0 };
		long misses{ 0 };
	};

	struct Report
	{
		std::filesystem::path buildDirectory;
		bool isConfigured{ false };
		bool hasInstalledDependencies{ false };
		bool isNinja{ false };
		double dependencySeconds{ 0 };
		double configureSeconds{ 0 };
		double buildSeconds{ 0 };
		std::string compilerCache;                 // "", "ccache", "sccache" or another launcher
		std::optional<CacheStatistics> statistics; // only when measured
		std::optional<std::vector<Step>> steps;    // only with Ninja
		long peakChildKib{ 0 };
		std::string configuration;     // only for multi-configuration generators
		std::optional<FileLock> lease; // holds `cache clean` off while the build is used
	};

	[[nodiscard]] Result<Report> Build(const Project& project, const BuildOptions& options);

	[[nodiscard]] Result<std::filesystem::path>
	FindExecutable(const std::filesystem::path& buildDirectory, const std::string& target, const std::string& configuration = {});
}
