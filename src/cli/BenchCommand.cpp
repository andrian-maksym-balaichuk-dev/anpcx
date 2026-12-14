#include <cli/ToolCommands.h>

#include <application/BenchmarkService.h>
#include <application/BuildService.h>
#include <application/Planner.h>
#include <application/SyncService.h>
#include <application/ToolchainService.h>
#include <artifact/Cache.h>
#include <composition/Registry.h>
#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <cli/Report.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <format>
#include <print>
#include <ranges>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;

		constexpr std::size_t DefaultRuns{ 10 };

		// Removes a directory anpcx made for itself, however the scope is left.
		struct Scratch
		{
			fs::path directory;

			explicit Scratch(fs::path path) : directory{ std::move(path) } {}
			Scratch(const Scratch&) = delete;
			Scratch& operator=(const Scratch&) = delete;
			Scratch(Scratch&&) = delete;
			Scratch& operator=(Scratch&&) = delete;
			~Scratch()
			{
				std::error_code error;
				fs::remove_all(directory, error);
			}
		};

		// Gives a file back the time it had, so that the user's own build does not see a change.
		struct KeptTime
		{
			fs::path file;
			fs::file_time_type time;

			explicit KeptTime(fs::path path) : file{ std::move(path) }, time{ fs::last_write_time(file) } {}
			KeptTime(const KeptTime&) = delete;
			KeptTime& operator=(const KeptTime&) = delete;
			KeptTime(KeptTime&&) = delete;
			KeptTime& operator=(KeptTime&&) = delete;
			~KeptTime()
			{
				std::error_code error;
				fs::last_write_time(file, time, error);
			}
		};

		Result<> Succeeded(const Result<int>& code)
		{
			if (!code)
			{
				return std::unexpected{ code.error() };
			}
			return (*code == 0) ? Result<>{} : Result<>{ Fail("exit code " + std::to_string(*code), ErrorKind::Failed) };
		}

		Result<> Nothing()
		{
			return {};
		}

		Result<> BuildOnce(const Project& project, const BuildOptions& build)
		{
			ANPCX_TRY(report, Build(DefaultComponents(), project, build));
			static_cast<void>(report);
			return {};
		}

		Result<Measurement> MeasureProgram(const Options& options, const std::vector<std::string>& command)
		{
			std::string output;
			return Measure(options.runs.value_or(DefaultRuns), options.warmup.value_or(1), Nothing, [&] {
				output.clear();
				return Succeeded(Run({ .arguments = command, .capture = &output }));
			});
		}

		Result<Measurement> MeasureRun(const Options& options, const Project& project, const BuildOptions& build)
		{
			const auto& components = DefaultComponents();
			ANPCX_TRY(plan, MakePlan(components, project, build));
			if (plan.system->findExecutable == nullptr)
			{
				return Fail("`bench run` is not implemented for this kind of project", ErrorKind::NotImplemented);
			}
			ANPCX_TRY(report, Execute(components, plan));
			ANPCX_TRY(program, plan.system->findExecutable(report, plan.options.target));
			std::vector<std::string> command{ program.string() };
			command.insert(command.end(), options.passthrough.begin(), options.passthrough.end());
			return MeasureProgram(options, command);
		}

		// The source file whose change the incremental scenario pretends.
		Result<fs::path> SourceToTouch(const Options& options, const fs::path& root)
		{
			std::error_code error;
			if (!options.touch.empty())
			{
				const auto file = fs::absolute(options.touch);
				return fs::is_regular_file(file, error) ? Result<fs::path>{ file } :
				                                          Fail("there is no " + file.string(), ErrorKind::Usage);
			}
			std::vector<fs::path> sources;
			for (fs::recursive_directory_iterator it{ root, error }, end; !error && (it != end); it.increment(error))
			{
				const auto name = it->path().filename().string();
				if (it->is_directory(error) && (name.starts_with('.') || (name == "build") || (name == "out")))
				{
					it.disable_recursion_pending();
				}
				else if (const auto extension = it->path().extension();
				         (extension == ".cpp") || (extension == ".cc") || (extension == ".c"))
				{
					sources.push_back(it->path());
				}
			}
			if (sources.empty())
			{
				return Fail("no source file was found; name one with --touch");
			}
			return std::ranges::min(sources);
		}

		Result<Measurement> MeasureIncremental(const Options& options, const Project& project, BuildOptions build)
		{
			ANPCX_TRY(source, SourceToTouch(options, project.root));
			// Its content is the same, so a compiler cache would answer for the compiler.
			build.policies.compilerCache = CachePolicy::Disabled;
			ANPCX_CHECK(BuildOnce(project, build));
			const KeptTime kept{ source };
			const auto touch = [&]() -> Result<> {
				std::error_code error;
				fs::last_write_time(source, fs::file_time_type::clock::now(), error);
				return error ? Result<>{ Fail("cannot touch " + source.string()) } : Result<>{};
			};
			return Measure(options.runs.value_or(DefaultRuns), options.warmup.value_or(1), touch, [&] {
				return BuildOnce(project, build);
			});
		}

		// Clean builds into anpcx's own directory, without a compiler cache; for `configure` only that phase counts.
		Result<Measurement> MeasureClean(const Options& options, const Project& project, BuildOptions build, const bool isConfigure)
		{
			build.policies.compilerCache = CachePolicy::Disabled;
			const fs::path directory{ build.buildDirectory };
			const auto wipe = [&]() -> Result<> {
				std::error_code error;
				fs::remove_all(directory, error);
				return error ? Result<>{ Fail("cannot empty " + directory.string()) } : Result<>{};
			};
			std::vector<double> configures;
			const auto warmup = options.warmup.value_or(1);
			std::size_t calls{ 0 };
			ANPCX_TRY(measurement, Measure(options.runs.value_or(DefaultRuns), warmup, wipe, [&]() -> Result<> {
				          ANPCX_TRY(report, Build(DefaultComponents(), project, build));
				          if (++calls > warmup)
				          {
					          configures.push_back(std::chrono::duration<double, std::milli>(report.configureTime).count());
				          }
				          return {};
			          }));
			if (isConfigure)
			{
				measurement.samples = std::move(configures);
			}
			return measurement;
		}

		// One build scenario. `build.buildDirectory` is a directory of anpcx's own where one is needed.
		Result<Measurement>
		MeasureBuild(const Options& options, const Project& project, const BuildOptions& build, const std::string& scenario)
		{
			if (scenario == "incremental")
			{
				return MeasureIncremental(options, project, build);
			}
			if (scenario == "noop")
			{
				ANPCX_CHECK(BuildOnce(project, build));
				return Measure(options.runs.value_or(DefaultRuns), options.warmup.value_or(1), Nothing, [&] {
					return BuildOnce(project, build);
				});
			}
			return MeasureClean(options, project, build, scenario == "configure");
		}

		Result<Measurement>
		MeasureScenario(const Options& options, const std::string& what, const std::string& scenario, const BuildOptions& build)
		{
			if (what == "startup")
			{
				return MeasureProgram(options, { options.program, "version" });
			}
			if ((what == "run") && (options.words.size() > 2))
			{
				// A single file: the warm-up compiles it, so what is timed is the cached run.
				return MeasureProgram(options, { options.program, "run", options.words.at(2) });
			}
			const auto& components = DefaultComponents();
			ANPCX_TRY(project, FindProject(components, fs::current_path(), options.build.mode));
			if (what == "sync")
			{
				return Measure(options.runs.value_or(DefaultRuns), options.warmup.value_or(1), Nothing, [&]() -> Result<> {
					ANPCX_TRY(synced, SynchronizeProject(components, project, build));
					static_cast<void>(synced);
					return {};
				});
			}
			if (what == "run")
			{
				return MeasureRun(options, project, build);
			}
			return MeasureBuild(options, project, build, scenario);
		}

		// Points the build at one side of --compare: a generator, or else a toolchain.
		Result<> UseVariant(const std::string& variant, BuildOptions& build)
		{
			const auto& components = DefaultComponents();
			const auto isGenerator = std::ranges::any_of(components.generators, [&](const GeneratorEntry& entry) {
				return entry.descriptor.id.value == variant;
			});
			if (isGenerator)
			{
				for (const auto& system : components.systems)
				{
					for (const auto& binding : system.descriptor.generators)
					{
						if ((system.descriptor.id.value == "cmake") && (binding.id.value == variant))
						{
							build.components.generator = binding.name;
						}
					}
				}
				return {};
			}
			ANPCX_TRY(toolchain, SelectToolchain(DiscoverToolchains(components), variant));
			SetEnvironment("CXX", toolchain.cxx.string());
			SetEnvironment("CC", CCompilerOf(toolchain.cxx).string());
			return {};
		}

		Result<> CheckBenchUsage(const Options& options, const std::string& what, const std::string& scenario)
		{
			const auto isKnown = (what == "build") || (what == "sync") || (what == "run") || (what == "startup");
			const auto isScenario =
			    (scenario == "noop") || (scenario == "clean") || (scenario == "configure") || (scenario == "incremental");
			const auto isBuildOnly = !options.scenario.empty() || !options.compare.empty() || !options.touch.empty();
			const auto operands = options.words.size() - 1;
			if (!isKnown || !isScenario || (isBuildOnly && (what != "build")) || (operands > ((what == "run") ? 2U : 1U)))
			{
				return Fail(
				    "usage: anpcx bench build|sync|startup|run [file] [--scenario noop|clean|configure|incremental] "
				    "[--compare <a>,<b>] [--touch <file>] [--runs <n>] [--warmup <n>] [--save <name>] [--baseline "
				    "<name>]",
				    ErrorKind::Usage);
			}
			for (const auto& name : { options.save, options.baseline })
			{
				if (!name.empty() && !IsValidName(name))
				{
					return Fail("'" + name + "' is not a valid baseline name", ErrorKind::Usage);
				}
			}
			const auto needsOwn = !options.compare.empty() || (scenario == "clean") || (scenario == "configure");
			if (needsOwn && !options.build.buildDirectory.empty())
			{
				return Fail("this benchmark makes its own build directory; leave out --build-dir", ErrorKind::Usage);
			}
			return {};
		}

		Json Report(const std::string& key, const Measurement& measurement, const BuildOptions& build)
		{
			const auto statistics = Summarize(measurement.samples);
			return { { "scenario", key },
				     { "median", statistics.median },
				     { "mean", statistics.mean },
				     { "deviation", statistics.deviation },
				     { "p95", statistics.p95 },
				     { "minimum", statistics.minimum },
				     { "maximum", statistics.maximum },
				     { "samples", measurement.samples },
				     { "failures", measurement.failures },
				     { "peakChildKib", PeakChildMemoryKib() },
				     { "environment",
				       { { "host", HostName() },
				         { "buildType", ToString(build.configuration.buildType) },
				         { "jobs", std::to_underlying(build.configuration.jobs) },
				         { "cxx", GetEnvironment("CXX") } } } };
		}

		void PrintReport(const Json& report)
		{
			const auto number = [&](const char* const key) { return report.at(key).get<double>(); };
			const auto succeeded = report.at("samples").size();
			std::println(
			    "{}: median {:.2f} ms, mean {:.2f} ms, deviation {:.2f} ms", report.at("scenario").get<std::string>(),
			    number("median"), number("mean"), number("deviation"));
			std::println("p95 {:.2f} ms, min {:.2f} ms, max {:.2f} ms", number("p95"), number("minimum"), number("maximum"));
			std::println(
			    "{} of {} runs succeeded, peak child memory {} KiB", succeeded,
			    succeeded + report.at("failures").get<std::size_t>(), report.at("peakChildKib").get<long>());
		}

		// `before` and `report` should differ in nothing but what is compared, so a baseline's surroundings are checked.
		void PrintComparison(const Json& before, const Json& report, const std::string& name, const bool isBaseline)
		{
			const auto previous = before.value("median", 0.0);
			if (previous <= 0)
			{
				return;
			}
			std::println("against {}: {:.2f} ms, now {:+.1f}%", name, previous, (report.at("median").get<double>() / previous - 1) * 100);
			if (isBaseline && (before.value("environment", Json{}) != report.at("environment")))
			{
				std::println(
				    "they were not measured alike: {} then, {} now", before.value("environment", Json{}).dump(),
				    report.at("environment").dump());
			}
		}

		// Measures each side of --compare in a build directory of its own and sets them beside the first.
		Result<int> Compare(const Options& options, const std::string& scenario)
		{
			ANPCX_TRY(project, FindProject(DefaultComponents(), fs::current_path(), options.build.mode));
			ANPCX_TRY(inUse, HoldCache());
			static_cast<void>(inUse); // held to the end of the scope
			const Scratch scratch{ CacheRoot() / "bench" /
				                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) };
			auto reports = Json::array();
			auto code = 0;
			for (const auto part : std::views::split(options.compare, ','))
			{
				const std::string variant{ part.begin(), part.end() };
				auto build = options.build;
				build.toolOutput = OutputRouting::Stderr;
				build.buildDirectory = scratch.directory / std::to_string(reports.size());
				ANPCX_CHECK(UseVariant(variant, build));
				ANPCX_TRY(measurement, MeasureBuild(options, project, build, scenario));
				code = (measurement.failures == 0) ? code : static_cast<int>(ErrorKind::Failed);
				reports.push_back(Report(std::format("build {} {}", scenario, variant), measurement, build));
			}
			if (options.format == OutputFormat::Json)
			{
				std::println("{}", Document({ { "reports", reports } }));
				return code;
			}
			for (const auto& report : reports)
			{
				PrintReport(report);
				if (&report != &reports.front())
				{
					PrintComparison(reports.front(), report, reports.front().at("scenario").get<std::string>(), false);
				}
			}
			return code;
		}
	}

	Result<int> BenchCommand(const Options& options)
	{
		const std::string what = (options.words.size() > 1) ? options.words.at(1) : "";
		const auto scenario = options.scenario.empty() ? std::string{ "noop" } : options.scenario;
		ANPCX_CHECK(CheckBenchUsage(options, what, scenario));
		if (!options.compare.empty())
		{
			return Compare(options, scenario);
		}
		// Beside the rest of the project's state, wherever in the project this runs.
		const auto around = FindProject(DefaultComponents(), fs::current_path());
		const auto baselines = (around ? around->root : fs::current_path()) / ".anpcx/bench";
		const auto key = (what == "build") ? what + " " + scenario : what;
		Json previous;
		if (!options.baseline.empty())
		{
			previous = Json::parse(ReadFile(baselines / (options.baseline + ".json")).value_or(""), nullptr, false);
			if (!previous.is_object() || (previous.value("scenario", "") != key))
			{
				return Fail("there is no baseline " + options.baseline + " of `" + key + "` here", ErrorKind::Usage);
			}
		}
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held to the end of the scope
		const Scratch scratch{ CacheRoot() / "bench" /
			                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) };
		auto build = options.build;
		build.toolOutput = OutputRouting::Stderr;
		if ((scenario == "clean") || (scenario == "configure"))
		{
			build.buildDirectory = scratch.directory;
		}
		ANPCX_TRY(measurement, MeasureScenario(options, what, scenario, build));
		const auto report = Report(key, measurement, options.build);
		if (!options.save.empty())
		{
			ANPCX_CHECK(WriteFile(baselines / (options.save + ".json"), report.dump(2)));
		}
		if (options.format == OutputFormat::Json)
		{
			std::println("{}", Document(report));
		}
		else
		{
			PrintReport(report);
			PrintComparison(previous.is_object() ? previous : Json::object(), report, options.baseline, true);
		}
		return (measurement.failures == 0) ? 0 : static_cast<int>(ErrorKind::Failed);
	}
}
