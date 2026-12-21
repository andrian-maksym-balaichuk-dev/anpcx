#pragma once

#include <acceleration/CompilerCache.h>
#include <model/CacheStatistics.h>
#include <model/Step.h>
#include <package/Environment.h>
#include <platform/FileLock.h>

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace anpcx
{
	using Seconds = std::chrono::duration<double>;

	/**
	 * @brief Whether the build system had to be configured.
	 */
	enum class ConfigureStatus : std::uint8_t
	{
		Skipped,
		Performed
	};

	/**
	 * @brief Whether a single file had to be compiled.
	 */
	enum class CompileStatus : std::uint8_t
	{
		Reused,
		Compiled
	};

	/**
	 * @brief What a build did and where its result is.
	 */
	struct BuildResult
	{
		std::filesystem::path buildDirectory;
		std::filesystem::path sourceDirectory;          /**< only where `test` needs it */
		std::vector<std::string> testArguments;         /**< what `test` has to repeat of the build */
		std::filesystem::path executable;               /**< single files only */
		CompileStatus compile{ CompileStatus::Reused }; /**< single files only */
		ConfigureStatus configure{ ConfigureStatus::Skipped };
		EnvironmentStatus dependencies{ EnvironmentStatus::Reused };
		Seconds dependencyTime{ 0 };
		Seconds configureTime{ 0 };
		Seconds buildTime{ 0 };
		std::string compilerCache;                 /**< "", a registered cache or another launcher */
		std::optional<CacheStatistics> statistics; /**< only when measured */
		std::optional<std::vector<Step>> steps;    /**< only when the build tool records them */
		long peakChildKib{ 0 };
		bool isUserConfigured{ false };   /**< a build directory anpcx did not configure */
		std::string configuration;        /**< only for multi-configuration generators */
		std::vector<std::string> notes;   /**< what was decided that the user should know */
		std::vector<std::string> reasons; /**< why a build would do work; only when explaining */
		std::string compiler;             /**< what the build directory records; only when explaining */
		std::optional<FileLock> lease;    /**< holds `cache clean` off while the build is used */
	};
}
