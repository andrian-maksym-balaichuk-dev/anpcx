#include <cli/Report.h>

#include <composition/Registry.h>
#include <platform/Host.h>
#include <platform/Process.h>
#include <registry/Registry.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cassert>
#include <print>
#include <utility>

namespace anpcx
{
	namespace
	{
		using Json = nlohmann::json;

		constexpr double KibPerMib{ 1024.0 };
		constexpr std::size_t SlowestShown{ 10 };

		bool IsCompile(const Step& step)
		{
			return step.output.ends_with(".o") || step.output.ends_with(".obj") || step.output.ends_with(".pcm");
		}

		double ToSeconds(const std::chrono::milliseconds duration)
		{
			return Seconds{ duration }.count();
		}

		void PrintSteps(std::vector<Step> steps)
		{
			if (steps.empty())
			{
				std::println("nothing was rebuilt; run `anpcx clean` first to profile a full build");
				return;
			}
			std::ranges::sort(steps, std::greater{}, &Step::duration);
			std::chrono::milliseconds compile{ 0 };
			std::chrono::milliseconds other{ 0 };
			auto units = 0L;
			for (const auto& step : steps)
			{
				(IsCompile(step) ? compile : other) += step.duration;
				units += IsCompile(step) ? 1 : 0;
			}
			std::println("compiled {} units: {:.2f}s summed; link and other steps: {:.2f}s summed", units, ToSeconds(compile), ToSeconds(other));
			std::println("slowest steps:");
			for (auto i = std::size_t{ 0 }; i < std::min(SlowestShown, steps.size()); ++i)
			{
				std::println("  {:8.2f}s  {}", ToSeconds(steps[i].duration), steps[i].output);
			}
			const auto& top = steps.front();
			if ((units > 3) && IsCompile(top) && (top.duration * 4 > compile))
			{
				std::println("hint: {} is over a quarter of all compile time; check its headers and templates", top.output);
			}
		}

		void PrintCache(const BuildResult& report)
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

		std::string_view ToString(const SupportLevel level)
		{
			switch (level)
			{
			case SupportLevel::Full: return "full";
			case SupportLevel::Partial: return "partial";
			case SupportLevel::Delegated: return "delegated";
			case SupportLevel::Unsupported: break;
			}
			return "unsupported";
		}

		std::string_view ToString(const Availability availability)
		{
			switch (availability)
			{
			case Availability::Available: return "available";
			case Availability::Missing: return "not installed";
			case Availability::Incompatible: return "other tool";
			default: assert(false); return "";
			}
		}

		Json ToJson(const std::vector<ComponentSupport>& components)
		{
			Json list = Json::array();
			for (const auto& component : components)
			{
				list.push_back(
				    { { "id", component.id },
				      { "name", component.name },
				      { "availability", ToString(component.availability) },
				      { "support",
				        { { "linux", ToString(component.support.linuxHost) },
				          { "macos", ToString(component.support.macOS) },
				          { "windows", ToString(component.support.windows) } } },
				      { "features", component.features },
				      { "worksWith", component.worksWith } });
			}
			return list;
		}

		std::string Joined(const std::vector<std::string_view>& words)
		{
			std::string text;
			for (const auto word : words) { text += (text.empty() ? "" : ", ") + std::string{ word }; }
			return text.empty() ? "-" : text;
		}

		void PrintComponents(const std::string_view title, const std::vector<ComponentSupport>& components)
		{
			std::println("{}:", title);
			for (const auto& component : components)
			{
				std::println(
				    "  {:12} {:13} {:10} {}{}", component.id, ToString(component.availability),
				    ToString(SupportOn(CurrentHost(), component.support)), Joined(component.features),
				    component.worksWith.empty() ? std::string{} : "; with " + Joined(component.worksWith));
			}
		}
	}

	std::string Document(Json body)
	{
		body["schema"] = JsonSchema;
		// Messages can quote a file name that is not UTF-8.
		return body.dump(2, ' ', false, Json::error_handler_t::replace);
	}

	std::string ToJson(const Error& error)
	{
		std::string_view kind{ "environment" };
		switch (error.kind)
		{
		case ErrorKind::Failed: kind = "failed"; break;
		case ErrorKind::Usage: kind = "usage"; break;
		case ErrorKind::Environment: break;
		case ErrorKind::NotImplemented: kind = "not-implemented"; break;
		default: assert(false); break;
		}
		Json body{ { "code", error.code.empty() ? std::string{ kind } : error.code },
			       { "kind", kind },
			       { "exitCode", std::to_underlying(error.kind) },
			       { "message", error.message },
			       { "suggestion", error.suggestion } };
		if (!error.file.empty())
		{
			body["location"] = { { "file", error.file }, { "line", error.line } };
		}
		return Document({ { "error", std::move(body) } });
	}

	std::string ToJson(const SupportReport& report)
	{
		return Document(
		    Json{ { "providers", ToJson(report.providers) },
		          { "systems", ToJson(report.systems) },
		          { "generators", ToJson(report.generators) },
		          { "compilerCaches", ToJson(report.caches) },
		          { "compilers", ToJson(report.compilers) },
		          { "tools", ToJson(report.tools) },
		          { "host", HostName() } });
	}

	void PrintSupport(const SupportReport& report)
	{
		std::println("host: {}", HostName());
		PrintComponents("providers", report.providers);
		PrintComponents("systems", report.systems);
		PrintComponents("generators", report.generators);
		PrintComponents("compilerCaches", report.caches);
		PrintComponents("compilers", report.compilers);
		PrintComponents("tools", report.tools);
	}

	std::string Summary(const BuildResult& report)
	{
		auto text =
		    std::format("anpcx: built in {:.2f}s", (report.dependencyTime + report.configureTime + report.buildTime).count());
		text += (report.configure == ConfigureStatus::Performed) ?
		    std::format(" (configure {:.2f}s", report.configureTime.count()) :
		    std::string{ " (configure skipped" };
		if (report.dependencies == EnvironmentStatus::Installed)
		{
			text += std::format(", dependencies {:.2f}s", report.dependencyTime.count());
		}
		if (report.steps)
		{
			text += std::format(", {} steps", report.steps->size());
		}
		if (report.statistics)
		{
			text +=
			    std::format(", {} {} hit / {} miss", report.compilerCache, report.statistics->hits, report.statistics->misses);
		}
		return text + ")";
	}

	std::string ToJson(const BuildResult& report)
	{
		Json json{ { "buildDirectory", report.buildDirectory.string() },
			       { "configured", report.configure == ConfigureStatus::Performed },
			       { "dependenciesInstalled", report.dependencies == EnvironmentStatus::Installed },
			       { "dependencySeconds", report.dependencyTime.count() },
			       { "configureSeconds", report.configureTime.count() },
			       { "buildSeconds", report.buildTime.count() },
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
				json["steps"].push_back({ { "output", step.output }, { "milliseconds", step.duration.count() } });
			}
		}
		return Document(std::move(json));
	}

	void PrintProfile(const BuildResult& report)
	{
		std::println("dependencies {:8.2f}s{}", report.dependencyTime.count(), (report.dependencies == EnvironmentStatus::Installed) ? "" : "  (unchanged)");
		std::println("configure    {:8.2f}s{}", report.configureTime.count(), (report.configure == ConfigureStatus::Performed) ? "" : "  (skipped)");
		std::println("build        {:8.2f}s", report.buildTime.count());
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
		const auto& components = DefaultComponents();
		const auto isInstalled = [](const auto& entry) {
			return Which(entry.descriptor.executables.front()).has_value();
		};
		if (report.compilerCache.empty() && std::ranges::none_of(components.caches, isInstalled))
		{
			std::println("hint: no compiler cache installed ({})", Choices(components.caches, [](const auto&) {
				             return true;
			             }));
		}
		const auto* const ninja = FindById(components.generators, "ninja");
		if (!report.steps && (ninja != nullptr) && !isInstalled(*ninja))
		{
			std::println("hint: install Ninja for faster no-op builds and step timings");
		}
	}
}
