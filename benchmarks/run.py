#!/usr/bin/env python3
"""Time anpcx against the tools it drives. Writes every sample to benchmarks/results/<os>/.

usage: benchmarks/run.py path/to/anpcx [--baseline path/to/other/anpcx] [--runs 30] [--only TEXT]
With --baseline, both binaries run the same scenarios on their own copies of the fixtures, in one random order.
The first run downloads fmt from ConanCenter into a throwaway Conan home.
"""
import argparse
import datetime
import hashlib
import json
import math
import os
import pathlib
import platform
import random
import shutil
import statistics
import subprocess
import sys
import tempfile
import time

from baseline import cpu

RECIPE = "[requires]\nfmt/12.1.0\n"
PROGRAM = '#include <fmt/core.h>\nint main() { fmt::print("{}\\n", 42); }\n'
PLAIN = '#include <cstdio>\nint main() { std::puts("42"); }\n'
PLAIN_PROJECT = """cmake_minimum_required(VERSION 3.25)
project(native LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
add_executable(native src/main.cpp)
"""
PROJECT = """cmake_minimum_required(VERSION 3.25)
project(app CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(fmt REQUIRED)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE fmt::fmt)
"""


def measure(command, cwd, env, log):
    """Wall milliseconds, peak RSS in KiB of the process and its largest waited child, and exit code."""
    start = time.perf_counter_ns()
    process = subprocess.Popen(command, cwd=cwd, env=env, stdout=log, stderr=log)
    _, status, usage = os.wait4(process.pid, 0)
    elapsed = (time.perf_counter_ns() - start) / 1e6
    process.returncode = os.waitstatus_to_exitcode(status)
    peak = usage.ru_maxrss // 1024 if sys.platform == "darwin" else usage.ru_maxrss
    return {"ms": round(elapsed, 3), "peak_rss_kib": peak, "exit": process.returncode}


def summarise(samples):
    times = sorted(s["ms"] for s in samples if s["exit"] == 0)
    if not times:
        return {"runs": 0, "failed": len(samples)}

    def rank(fraction):
        return times[min(len(times) - 1, max(0, round(fraction * len(times)) - 1))]

    return {
        "runs": len(times), "failed": len(samples) - len(times),
        "median_ms": statistics.median(times), "p90_ms": rank(0.90),
        "p95_ms": rank(0.95) if len(times) >= 20 else None,
        "min_ms": times[0], "max_ms": times[-1],
        "stdev_ms": round(statistics.stdev(times), 3) if len(times) > 1 else 0.0,
        "median_peak_rss_kib": statistics.median(s["peak_rss_kib"] for s in samples if s["exit"] == 0),
    }


def compare(candidate, baseline):
    """Median difference in ms and the two-sided p of a Mann-Whitney U test (normal approximation)."""
    first = [s["ms"] for s in candidate if s["exit"] == 0]
    second = [s["ms"] for s in baseline if s["exit"] == 0]
    if not first or not second:
        return None
    ordered = sorted([(v, 0) for v in first] + [(v, 1) for v in second])
    total, index, ties, ranks = len(ordered), 0, 0, 0.0
    while index < total:
        end = index
        while end < total and ordered[end][0] == ordered[index][0]:
            end += 1
        ties += (end - index) ** 3 - (end - index)
        ranks += sum((index + end + 1) / 2 for i in range(index, end) if ordered[i][1] == 0)
        index = end
    n, m = len(first), len(second)
    u = ranks - n * (n + 1) / 2
    variance = n * m / 12 * (total + 1 - ties / (total * (total - 1)))
    p = math.erfc(max(0.0, abs(u - n * m / 2) - 0.5) / math.sqrt(2 * variance)) if variance else 1.0
    delta = statistics.median(first) - statistics.median(second)
    verdict = "same" if p >= 0.01 else "slower" if delta > 0 else "faster"
    return {"delta_ms": round(delta, 3), "p": p, "verdict": verdict}


def version(tool):
    if not shutil.which(tool):
        return None
    return subprocess.run([tool, "--version"], capture_output=True, text=True).stdout.splitlines()[0]


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def source():
    """The commit of this checkout and whether it had uncommitted changes."""
    def git(*arguments):
        return subprocess.run(["git", "-C", str(pathlib.Path(__file__).parent), *arguments], capture_output=True,
                              text=True).stdout.strip()
    return {"commit": git("rev-parse", "HEAD"), "dirty": bool(git("status", "--porcelain"))}


def identify(binary):
    """What a report needs to know about one anpcx binary."""
    digest = sha256(binary.read_bytes())
    manifest = binary.parent / "baseline.json"
    if manifest.exists():
        recorded = json.loads(manifest.read_text())
        if recorded["binary_sha256"] == digest:
            return recorded | {"version": version(str(binary)), "source_from": "baseline manifest"}
    # Right only for a binary built from this checkout as it is now.
    return source() | {"binary_sha256": digest, "version": version(str(binary)), "source_from": "this checkout"}


class Fixture:
    """One binary's projects, caches and scenarios, so that two binaries never share any state."""

    def __init__(self, anpcx, work, env):
        self.anpcx, self.work = anpcx, work
        self.env = env | {"CONAN_HOME": str(work / "conan"), "ANPCX_CACHE_DIR": str(work / "cache"),
                          "CCACHE_DIR": str(work / "ccache")}
        self.app, self.other = work / "app", work / "other"
        for directory in (self.app, self.other):
            directory.mkdir(parents=True)
            (directory / "conanfile.txt").write_text(RECIPE)
            (directory / "CMakeLists.txt").write_text(PROJECT)
            (directory / "main.cpp").write_text(PROGRAM)
        (work / "with_fmt.cpp").write_text(PROGRAM)
        (work / "plain.cpp").write_text(PLAIN)
        self.native, self.edited, self.cold = work / "native", work / "edited", work / "cold"
        for directory, name in ((self.native, "native"), (self.edited, "edited"), (self.cold, "cold")):
            (directory / "src").mkdir(parents=True)
            (directory / "anpcx.toml").write_text(f'[project]\nname = "{name}"\n')
            (directory / "src/main.cpp").write_text(PLAIN)
        self.plain = work / "plain"
        (self.plain / "src").mkdir(parents=True)
        (self.plain / "src/main.cpp").write_text(PLAIN)
        (self.plain / "CMakeLists.txt").write_text(PLAIN_PROJECT)
        self.edits = 0

    def setup(self, command, cwd=None, env=None):
        subprocess.run(command, cwd=cwd or self.work, env=env or self.env, check=True, capture_output=True,
                       timeout=1800)

    def prepare(self, tools):
        """Fills the caches and returns (name, command, directory, preparation, environment) for each scenario."""
        anpcx, work, app, other, native = self.anpcx, self.work, self.app, self.other, self.native
        self.setup(["conan", "profile", "detect"])
        self.setup([anpcx, "build"], app)
        self.setup([anpcx, "sync"], other)
        self.setup([anpcx, "run", "with_fmt.cpp", "--with", "fmt@12.1.0"])
        self.setup([anpcx, "run", "plain.cpp"])
        self.setup([anpcx, "build"], native)
        self.setup([anpcx, "build"], self.plain)
        self.setup([anpcx, "build"], self.edited)
        build = app / ".anpcx/build/default"
        if not build.is_dir():
            build = next((app / ".anpcx/build").iterdir())

        def forget():  # make `other` look like a project anpcx has never seen
            shutil.rmtree(other / ".anpcx", ignore_errors=True)
            (other / "anpcx.lock").unlink(missing_ok=True)
            shutil.rmtree(work / "direct-other", ignore_errors=True)

        def edit():
            self.edits += 1
            (self.edited / "src/main.cpp").write_text(PLAIN + f"// {self.edits}\n")

        def clean():
            shutil.rmtree(self.cold / ".anpcx", ignore_errors=True)

        scenarios = [
            ("startup: anpcx --version", [anpcx, "--version"], work, None),
            ("no-op build: anpcx build", [anpcx, "build"], app, None),
            ("no-op build: plain CMake project", [anpcx, "build"], self.plain, None),
            ("no-op build: anpcx.toml project", [anpcx, "build"], native, None),
            ("unchanged deps: anpcx sync", [anpcx, "sync"], app, None),
            ("new project, cached deps: anpcx sync", [anpcx, "sync"], other, forget),
            ("cached single file: anpcx run", [anpcx, "run", "plain.cpp"], work, None),
            ("cached single file with fmt: anpcx run", [anpcx, "run", "with_fmt.cpp", "--with", "fmt@12.1.0"], work,
             None),
            ("incremental build: anpcx.toml project", [anpcx, "build"], self.edited, edit),
            ("cold build: anpcx.toml project", [anpcx, "build", "--no-cache"], self.cold, clean),
        ]
        if tools:
            scenarios += self.tool_scenarios(build, forget)
        return [(*s, self.env) for s in scenarios]

    def tool_scenarios(self, build, forget):
        """The same work done with the tools directly."""
        anpcx, work, app, other = self.anpcx, self.work, self.app, self.other
        # The baseline is the command anpcx itself gives Conan for this project, so both sides do the same work.
        real, calls, wrapper = shutil.which("conan"), work / "calls", work / "wrapper"
        wrapper.mkdir()
        (wrapper / "conan").write_text(f'#!/bin/sh\nprintf "%s\\n" "$@" > "{calls}"\nexec "{real}" "$@"\n')
        (wrapper / "conan").chmod(0o755)
        recording = self.env | {"PATH": f"{wrapper}{os.pathsep}{self.env['PATH']}"}
        self.setup([anpcx, "sync", "--refresh"], app, recording)
        arguments = [a for a in calls.read_text().splitlines()
                     if not a.startswith(("--output-folder=", "--lockfile-out="))]
        conan = ["conan", *arguments, "--lockfile-out=" + str(work / "direct.lock")]
        self.setup(conan + ["--output-folder=" + str(work / "direct")], app)
        return [
            ("no-op build: ninja", ["ninja", "-C", str(build)], app, None),
            ("no-op build: cmake --build", ["cmake", "--build", str(build)], app, None),
            ("unchanged deps: conan install", conan + ["--output-folder=" + str(work / "direct")], app, None),
            ("new project, cached deps: conan install", conan + ["--output-folder=" + str(work / "direct-other")],
             other, forget),
        ]


def spawns(command, cwd, prepare, env, log):
    """How many processes anpcx itself started in one run; None for a binary too old to say."""
    record = pathlib.Path(env["ANPCX_CACHE_DIR"]).parent / "spawns"
    record.unlink(missing_ok=True)
    if prepare:
        prepare()
    measure(command, cwd, env | {"ANPCX_SPAWN_LOG": str(record)}, log)
    return len(record.read_text().splitlines()) if record.exists() else 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("anpcx", type=pathlib.Path)
    parser.add_argument("--baseline", type=pathlib.Path)
    parser.add_argument("--runs", type=int, default=30)
    parser.add_argument("--only", action="append", help="only scenarios whose name contains this; may be repeated")
    parser.add_argument("--results", type=pathlib.Path, default=pathlib.Path(__file__).parent / "results")
    options = parser.parse_args()
    binaries = {"candidate": options.anpcx.resolve(strict=True)}
    if options.baseline:
        binaries["baseline"] = options.baseline.resolve(strict=True)

    with tempfile.TemporaryDirectory(prefix="anpcx-bench-") as temporary:
        work = pathlib.Path(temporary).resolve()
        env = dict(os.environ)
        for name in ("CXXFLAGS", "CFLAGS", "LDFLAGS", "CMAKE_GENERATOR", "ANPCX_SPAWN_LOG"):
            env.pop(name, None)
        scenarios = []
        for label, binary in binaries.items():
            fixture = Fixture(str(binary), work / label, env)
            for scenario in fixture.prepare(tools=label == "candidate"):
                if not options.only or any(text in scenario[0] for text in options.only):
                    scenarios.append((label, *scenario))

        samples = {label: {} for label in binaries}
        for label, name, *_ in scenarios:
            samples[label][name] = []
        order = [s for s in scenarios for _ in range(options.runs)]
        seed = random.randrange(2**32)
        random.Random(seed).shuffle(order)  # interleaved, so drift hits every scenario and binary alike
        with open(work / "output.log", "w") as log:
            for label, name, command, cwd, prepare, environment in order:
                if prepare:
                    prepare()
                samples[label][name].append(measure(command, cwd, environment, log))
            # Counted apart from the timed runs, so counting costs them nothing.
            processes = {label: {} for label in binaries}
            for label, name, command, cwd, prepare, environment in scenarios:
                if command[0] == str(binaries[label]):
                    processes[label][name] = spawns(command, cwd, prepare, environment, log)
        for label, counts in processes.items():
            if not any(counts.values()):  # it never wrote the record, so it cannot
                processes[label] = {name: None for name in counts}

        system = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")
        fixtures = (RECIPE + PROGRAM + PLAIN + PROJECT + PLAIN_PROJECT).encode()
        report = {
            "date": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
            "machine": {"os": platform.platform(), "arch": platform.machine(), "cpus": os.cpu_count(),
                        "cpu": cpu(), "load_average_after": os.getloadavg()},
            "tools": {tool: version(tool) for tool in ("conan", "cmake", "ninja", "ccache", "c++")},
            "binaries": {label: identify(binary) for label, binary in binaries.items()},
            "fixture_sha256": sha256(fixtures),
            "cache_state": "warm; private Conan, ccache and anpcx caches",
            "order_seed": seed,
            "summary": {label: {n: summarise(v) for n, v in values.items()} for label, values in samples.items()},
            "processes": processes,
            "comparison": {name: compare(values, samples["baseline"][name])
                           for name, values in samples["candidate"].items()
                           if name in samples.get("baseline", {})},
            "samples": samples,
        }
        directory = options.results / system
        directory.mkdir(parents=True, exist_ok=True)
        output = directory / (report["date"].replace(":", "") + ".json")
        output.write_text(json.dumps(report, indent=1) + "\n")

    print("| Scenario | binary | median ms | p95 ms | stdev | peak RSS MiB | processes | runs | failed |")
    print("|---|---|---|---|---|---|---|---|---|")
    for label, summary in report["summary"].items():
        for name, s in summary.items():
            started = report["processes"][label].get(name)
            started = "-" if started is None else started
            if s["runs"]:
                p95 = "-" if s["p95_ms"] is None else f"{s['p95_ms']:.2f}"
                print(f"| {name} | {label} | {s['median_ms']:.2f} | {p95} | {s['stdev_ms']:.2f} |"
                      f" {s['median_peak_rss_kib'] / 1024:.0f} | {started} | {s['runs']} | {s['failed']} |")
            else:
                print(f"| {name} | {label} | - | - | - | - | {started} | 0 | {s['failed']} |")
    if report["comparison"]:
        print("\n| Scenario | candidate - baseline, ms | p | verdict |\n|---|---|---|---|")
        for name, c in report["comparison"].items():
            if c:
                print(f"| {name} | {c['delta_ms']:+.3f} | {c['p']:.2g} | {c['verdict']} |")
    print(f"\nraw samples: {output}")
    return 1 if any(s["failed"] for summary in report["summary"].values() for s in summary.values()) else 0


if __name__ == "__main__":
    sys.exit(main())
