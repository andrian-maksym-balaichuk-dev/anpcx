#include <application/Optimizer.h>

#include <algorithm>
#include <format>

namespace anpcx
{
	namespace
	{
		using namespace std::chrono_literals;

		constexpr long FewestMeaningfulLookups{ 10 };
		constexpr std::chrono::milliseconds SlowStep{ 10s };
		constexpr std::size_t MostSlowSteps{ 3 };
		constexpr long KibPerMib{ 1024 };

		bool IsCompilation(const Step& step)
		{
			return step.output.ends_with(".o") || step.output.ends_with(".obj");
		}
	}

	namespace
	{
		void CheckTools(const Evidence& evidence, std::vector<Recommendation>& found)
		{
			if (evidence.isCacheWanted && !evidence.hasCompilerCache)
			{
				found.push_back(
				    { .id = "cache-missing",
				      .title = "Install ccache or sccache",
				      .reason = "no compiler cache is installed, so identical sources are compiled again" });
			}
			if (evidence.isCacheOffInManifest)
			{
				found.push_back(
				    { .id = "cache-off",
				      .title = "Use the compiler cache",
				      .reason = "anpcx.toml turns it off although one is installed",
				      .setting = Setting{ .key = "cache", .value = "true" } });
			}
			if (evidence.isCMake && !evidence.isNinjaInstalled)
			{
				found.push_back({ .id = "ninja-missing", .title = "Install Ninja", .reason = "CMake falls back to a slower generator without it" });
			}
			if (evidence.isNinjaInstalled && !evidence.manifestGenerator.empty() && (evidence.manifestGenerator != "ninja"))
			{
				found.push_back(
				    { .id = "generator",
				      .title = "Build with Ninja",
				      .reason = "anpcx.toml names " + evidence.manifestGenerator + " although Ninja is installed",
				      .setting = Setting{ .key = "generator", .value = "\"ninja\"" } });
			}
			if (evidence.isUnlocked)
			{
				found.push_back(
				    { .id = "lockfile",
				      .title = "Run `anpcx lock`",
				      .reason = "without anpcx.lock the dependencies are resolved anew, and may change under you",
				      .category = RecommendationCategory::Dependencies });
			}
		}

		void CheckMemory(const Evidence& evidence, std::vector<Recommendation>& found)
		{
			if ((evidence.peakChildKib <= 0) || (evidence.memoryKib <= 0) ||
			    (evidence.jobs * evidence.peakChildKib <= evidence.memoryKib))
			{
				return;
			}
			const auto jobs = std::max(1L, evidence.memoryKib / evidence.peakChildKib);
			found.push_back(
			    { .id = "jobs-memory",
			      .title = std::format("Limit the build to {} jobs", jobs),
			      .reason = std::format(
			          "{} jobs of up to {} MiB do not fit into {} MiB", evidence.jobs,
			          evidence.peakChildKib / KibPerMib, evidence.memoryKib / KibPerMib),
			      .category = RecommendationCategory::Memory,
			      .setting = Setting{ .key = "jobs", .value = std::to_string(jobs) } });
		}

		void CheckStatistics(const CacheStatistics& statistics, std::vector<Recommendation>& found)
		{
			const auto lookups = statistics.hits + statistics.misses;
			if ((lookups >= FewestMeaningfulLookups) && (statistics.hits * 2 < lookups))
			{
				found.push_back(
				    { .id = "cache-misses",
				      .title = "Look at the compiler cache's misses",
				      .reason = std::format(
				          "only {} of {} compilations came from it; expected after real source changes", statistics.hits, lookups) });
			}
		}

		void CheckSteps(std::vector<Step> steps, std::vector<Recommendation>& found)
		{
			const auto seconds = [](const std::chrono::milliseconds time) {
				return std::chrono::duration<double>(time).count();
			};
			std::ranges::sort(steps, std::ranges::greater{}, &Step::duration);
			std::size_t compilations{ 0 };
			auto total = 0ms;
			auto linking = 0ms;
			for (const auto& step : steps)
			{
				total += step.duration;
				linking += IsCompilation(step) ? 0ms : step.duration;
				if (IsCompilation(step) && (step.duration >= SlowStep) && (compilations < MostSlowSteps))
				{
					++compilations;
					found.push_back(
					    { .id = "slow-" + std::to_string(compilations),
					      .title = "Look into " + step.output,
					      .reason = std::format("it took {:.1f} s to compile", seconds(step.duration)) });
				}
			}
			if ((linking >= SlowStep) && (linking * 3 > total))
			{
				found.push_back(
				    { .id = "linker",
				      .title = "Try a faster linker such as mold or lld",
				      .reason = std::format("linking is {:.1f} of {:.1f} s of build steps", seconds(linking), seconds(total)) });
			}
		}
	}

	std::vector<Recommendation> Analyze(const Evidence& evidence)
	{
		std::vector<Recommendation> found;
		CheckTools(evidence, found);
		CheckMemory(evidence, found);
		if (evidence.statistics)
		{
			CheckStatistics(*evidence.statistics, found);
		}
		if (evidence.steps)
		{
			CheckSteps(*evidence.steps, found);
		}
		return found;
	}
}
