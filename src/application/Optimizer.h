#pragma once

#include <model/CacheStatistics.h>
#include <model/Step.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief What is known about a project's builds. Some of it needs a build.
	 */
	struct Evidence
	{
		bool isCacheWanted{ true };
		bool hasCompilerCache{ false };
		bool isCMake{ false };
		bool isNinjaInstalled{ false };
		std::optional<CacheStatistics> statistics;
		std::optional<std::vector<Step>> steps;
		bool isCacheOffInManifest{ false }; /**< although a compiler cache is installed */
		std::string manifestGenerator;      /**< what anpcx.toml names */
		bool isUnlocked{ false };           /**< dependencies without anpcx.lock */
		long jobs{ 0 };                     /**< compilations at once */
		long memoryKib{ 0 };                /**< of the machine */
		long peakChildKib{ 0 };             /**< of the largest compiler or linker of the measured build */
	};

	/**
	 * @brief What a recommendation is about.
	 */
	enum class RecommendationCategory : std::uint8_t
	{
		Build,
		Dependencies,
		Memory
	};

	/**
	 * @brief A key of [build] in anpcx.toml and its value, as TOML writes it.
	 */
	struct Setting
	{
		std::string key;
		std::string value;
	};

	/**
	 * @brief Something worth changing, and why.
	 */
	struct Recommendation
	{
		std::string id; /**< what `--apply` takes */
		std::string title;
		std::string reason;
		RecommendationCategory category{ RecommendationCategory::Build };
		std::optional<Setting> setting; /**< what `--apply` writes; empty when only the user can act */
	};

	/**
	 * @brief Applies every rule to the evidence.
	 *
	 * @param evidence What is known.
	 * @return The recommendations, none when nothing stands out.
	 */
	[[nodiscard]] std::vector<Recommendation> Analyze(const Evidence& evidence);
}
