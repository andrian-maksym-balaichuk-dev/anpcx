// Times `cx` against the equivalent raw CMake commands on an existing CMake project.
// usage: cx_benchmarks <cx binary> <project directory> [runs]
// Needs cmake, ninja and ccache. Uses its own build and cache directories under the temp directory.
#include <cx/system/Process.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <print>
#include <span>

namespace
{
	namespace Fs = std::filesystem;

	constexpr int DefaultRuns{ 5 };
	constexpr int FastRunsFactor{ 6 };

	void Require(const Cx::Command& command)
	{
		auto quiet = command;
		std::string output;
		quiet.capture = &output;
		const auto status = Cx::Run(quiet);
		if (!status || (*status != 0))
		{
			std::println(stderr, "failed: {}\n{}", command.arguments.front(), output);
			std::exit(1); // NOLINT(concurrency-mt-unsafe): single-threaded
		}
	}

	void Measure(const std::string_view name, const int runs, const std::function<void()>& setUp, const Cx::Command& command)
	{
		std::vector<double> times;
		for (auto i = 0; i < runs; ++i)
		{
			setUp();
			const auto start = std::chrono::steady_clock::now();
			Require(command);
			times.push_back(std::chrono::duration<double, std::milli>{ std::chrono::steady_clock::now() - start }.count());
		}
		std::ranges::sort(times);
		const auto last = times.size() - 1;
		std::println("| {} | {:.1f} | {:.1f} | {} |", name, times.at(times.size() / 2), times.at(last * 9 / 10), runs);
	}
}

int main(int argc, char** argv) // NOLINT(bugprone-exception-escape)
{
	const std::span arguments{ argv, static_cast<std::size_t>(argc) };
	if (arguments.size() < 3)
	{
		std::println(stderr, "usage: cx_benchmarks <cx> <project> [runs]");
		return 2;
	}
	const auto cx = Fs::absolute(arguments[1]).string();
	const auto project = Fs::canonical(arguments[2]);
	const auto runs = (arguments.size() > 3) ? std::atoi(arguments[3]) : DefaultRuns; // NOLINT(cert-err34-c)
	const auto work = Fs::temp_directory_path() / "cx-benchmarks";
	Fs::remove_all(work);
	Fs::create_directories(work);
	Fs::current_path(project);

	const auto raw = (work / "raw").string();
	const Cx::Environment cacheDirectory{ { "CCACHE_DIR", (work / "ccache").string() } };
	auto launched = cacheDirectory;
	launched["CMAKE_C_COMPILER_LAUNCHER"] = "ccache";
	launched["CMAKE_CXX_COMPILER_LAUNCHER"] = "ccache";

	const Cx::Command configure{ .arguments = { "cmake", "-S", project.string(), "-B", raw, "-G", "Ninja" } };
	const Cx::Command build{ .arguments = { "cmake", "--build", raw } };
	const auto withEnvironment = [](Cx::Command command, const Cx::Environment& environment) {
		command.environment = environment;
		return command;
	};
	const auto cxCommand = [&](std::vector<std::string> extra, const Cx::Environment& environment) {
		std::vector<std::string> all{ cx };
		all.insert(all.end(), extra.begin(), extra.end());
		return Cx::Command{ .arguments = all, .environment = environment };
	};
	// A fresh clone: no build directory, the compiler cache as it was left.
	const auto freshRaw = [&](const Cx::Environment& environment) {
		return [&, environment] {
			Fs::remove_all(raw);
			Require(withEnvironment(configure, environment));
		};
	};
	const auto cleanCx = [&] { Require(cxCommand({ "clean" }, {})); };
	const auto nothing = [] {};

	std::println("| Scenario | median ms | p90 ms | runs |\n|---|---|---|---|");
	Measure("cx --version", runs * FastRunsFactor, nothing, cxCommand({ "--version" }, {}));
	Measure("cx inspect", runs * FastRunsFactor, nothing, cxCommand({ "inspect" }, {}));

	// Cold: configure and compile everything, no compiler cache.
	const auto* const shell = R"(cmake -S "$0" -B "$1" -G Ninja >/dev/null && cmake --build "$1")";
	Measure("cold, cmake + ninja", runs, [&] { Fs::remove_all(raw); }, { .arguments = { "sh", "-c", shell, project.string(), raw } });
	Measure("cold, cx build --no-cache", runs, cleanCx, cxCommand({ "build", "--no-cache" }, {}));

	// Fresh build directory with a filled ccache.
	freshRaw(launched)();
	Require(withEnvironment(build, launched));
	cleanCx();
	Require(cxCommand({ "build" }, cacheDirectory));
	Measure(
	    "warm ccache, cmake + ninja", runs, [&] { Fs::remove_all(raw); },
	    { .arguments = { "sh", "-c", shell, project.string(), raw }, .environment = launched });
	Measure("warm ccache, cx build", runs, cleanCx, cxCommand({ "build" }, cacheDirectory));

	Measure("no-op, cmake --build", runs * FastRunsFactor, nothing, withEnvironment(build, launched));
	Measure("no-op, ninja", runs * FastRunsFactor, nothing, { .arguments = { "ninja", "-C", raw } });
	Measure("no-op, cx build", runs * FastRunsFactor, nothing, cxCommand({ "build" }, cacheDirectory));

	Require(cxCommand({ "clean" }, {}));
	Fs::remove_all(work);
}
