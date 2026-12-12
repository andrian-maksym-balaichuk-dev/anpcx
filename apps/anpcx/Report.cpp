#include <Report.h>

#include <anpcx/system/Process.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <print>

namespace Anpcx
{
	namespace
	{
		using Json = nlohmann::json;

		constexpr double MillisecondsPerSecond{ 1000.0 };
		constexpr double KibPerMib{ 1024.0 };
		constexpr std::size_t SlowestShown{ 10 };

		bool IsCompile(const Step& step)
		{
			return step.output.ends_with(".o") || step.output.ends_with(".obj") || step.output.ends_with(".pcm");
		}

		double ToSeconds(const long milliseconds)
		{
			return static_cast<double>(milliseconds) / MillisecondsPerSecond;
		}

		void PrintSteps(std::vector<Step> steps)
		{
			if (steps.empty())
			{
				std::println("nothing was rebuilt; run `anpcx clean` first to profile a full build");
				return;
			}
			std::ranges::sort(steps, std::greater{}, &Step::milliseconds);
			auto compile = 0L;
			auto other = 0L;
			auto units = 0L;
			for (const auto& step : steps)
			{
				(IsCompile(step) ? compile : other) += step.milliseconds;
				units += IsCompile(step) ? 1 : 0;
			}
			std::println("compiled {} units: {:.2f}s summed; link and other steps: {:.2f}s summed", units, ToSeconds(compile), ToSeconds(other));
			std::println("slowest steps:");
			for (auto i = std::size_t{ 0 }; i < std::min(SlowestShown, steps.size()); ++i)
			{
				std::println("  {:8.2f}s  {}", ToSeconds(steps[i].milliseconds), steps[i].output);
			}
			const auto& top = steps.front();
			if ((units > 3) && IsCompile(top) && (top.milliseconds * 4 > compile))
			{
				std::println("hint: {} is over a quarter of all compile time; check its headers and templates", top.output);
			}
		}

		void PrintCache(const Report& report)
		{
			if (report.compilerCache.empty())
			{
				std::println("compiler cache: none");
			}
			else if (report.statistics)
			{
				std::println(
				    "compiler cache: {}, {} hit / {} miss", report.compilerCache, report.statistics->hits,
				    report.statistics->misses);
			}
			else
			{
				std::println("compiler cache: {} (no statistics for this build)", report.compilerCache);
			}
		}
	}

	std::string Summary(const Report& report)
	{
		auto text = std::format("anpcx: built in {:.2f}s", report.dependencySeconds + report.configureSeconds + report.buildSeconds);
		text += report.isConfigured ? std::format(" (configure {:.2f}s", report.configureSeconds) :
		                              std::string{ " (configure skipped" };
		if (report.hasInstalledDependencies)
		{
			text += std::format(", dependencies {:.2f}s", report.dependencySeconds);
		}
		if (report.steps)
		{
			text += std::format(", {} steps", report.steps->size());
		}
		if (report.statistics)
		{
			text += std::format(", ccache {} hit / {} miss", report.statistics->hits, report.statistics->misses);
		}
		return text + ")";
	}

	std::string ToJson(const Report& report)
	{
		Json json{ { "buildDirectory", report.buildDirectory.string() },
			       { "configured", report.isConfigured },
			       { "dependenciesInstalled", report.hasInstalledDependencies },
			       { "dependencySeconds", report.dependencySeconds },
			       { "configureSeconds", report.configureSeconds },
			       { "buildSeconds", report.buildSeconds },
			       { "compilerCache", nullptr },
			       { "cacheHits", nullptr },
			       { "cacheMisses", nullptr },
			       { "peakChildMemoryKiB", report.peakChildKib },
			       { "steps", nullptr } };
		if (!report.compilerCache.empty())
		{
			json["compilerCache"] = report.compilerCache;
		}
		if (report.statistics)
		{
			json["cacheHits"] = report.statistics->hits;
			json["cacheMisses"] = report.statistics->misses;
		}
		if (report.steps)
		{
			json["steps"] = Json::array();
			for (const auto& step : *report.steps)
			{
				json["steps"].push_back({ { "output", step.output }, { "milliseconds", step.milliseconds } });
			}
		}
		return json.dump(2);
	}

	void PrintProfile(const Report& report)
	{
		std::println("dependencies {:8.2f}s{}", report.dependencySeconds, report.hasInstalledDependencies ? "" : "  (unchanged)");
		std::println("configure    {:8.2f}s{}", report.configureSeconds, report.isConfigured ? "" : "  (skipped)");
		std::println("build        {:8.2f}s", report.buildSeconds);
		std::println("peak memory  {:8.0f} MiB (largest child process)", static_cast<double>(report.peakChildKib) / KibPerMib);
		PrintCache(report);
		if (report.steps)
		{
			PrintSteps(*report.steps);
		}
		else
		{
			std::println("per-step timings: unavailable (needs the Ninja generator)");
		}
		if (report.compilerCache.empty() && !Which("ccache") && !Which("sccache"))
		{
			std::println("hint: no compiler cache installed (ccache or sccache)");
		}
		if (!report.isNinja && !Which("ninja"))
		{
			std::println("hint: install Ninja for faster no-op builds and step timings");
		}
	}
}
