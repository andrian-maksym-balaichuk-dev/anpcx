#!/usr/bin/env python3
"""Time anpcx against the tools it drives. Writes every sample to benchmarks/results/<os>/.

usage: benchmarks/run.py path/to/anpcx [--runs 30]
The first run downloads fmt from ConanCenter into a throwaway Conan home.
"""
import argparse
import datetime
import json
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

RECIPE = "[requires]\nfmt/12.1.0\n"
PROGRAM = '#include <fmt/core.h>\nint main() { fmt::print("{}\\n", 42); }\n'
PLAIN = '#include <cstdio>\nint main() { std::puts("42"); }\n'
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


def version(tool):
    if not shutil.which(tool):
        return None
    return subprocess.run([tool, "--version"], capture_output=True, text=True).stdout.splitlines()[0]


def source():
    """The commit of this checkout and whether it had uncommitted changes."""
    def git(*arguments):
        return subprocess.run(["git", "-C", str(pathlib.Path(__file__).parent), *arguments], capture_output=True,
                              text=True).stdout.strip()
    return {"commit": git("rev-parse", "HEAD"), "dirty": bool(git("status", "--porcelain"))}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("anpcx", type=pathlib.Path)
    parser.add_argument("--runs", type=int, default=30)
    parser.add_argument("--results", type=pathlib.Path, default=pathlib.Path(__file__).parent / "results")
    options = parser.parse_args()
    anpcx = str(options.anpcx.resolve(strict=True))

    with tempfile.TemporaryDirectory(prefix="anpcx-bench-") as temporary:
        work = pathlib.Path(temporary).resolve()
        env = os.environ | {"CONAN_HOME": str(work / "conan"), "ANPCX_CACHE_DIR": str(work / "cache"),
                            "CCACHE_DIR": str(work / "ccache")}
        for name in ("CXXFLAGS", "CFLAGS", "LDFLAGS", "CMAKE_GENERATOR"):
            env.pop(name, None)
        app, other = work / "app", work / "other"
        for directory in (app, other):
            directory.mkdir()
            (directory / "conanfile.txt").write_text(RECIPE)
            (directory / "CMakeLists.txt").write_text(PROJECT)
            (directory / "main.cpp").write_text(PROGRAM)
        (work / "with_fmt.cpp").write_text(PROGRAM)
        (work / "plain.cpp").write_text(PLAIN)

        def setup(command, cwd=work):
            subprocess.run(command, cwd=cwd, env=env, check=True, capture_output=True, timeout=1800)

        setup(["conan", "profile", "detect"])
        # The baseline is the command anpcx itself gives Conan for this project, so both sides do the same work.
        real, calls, wrapper = shutil.which("conan"), work / "calls", work / "wrapper"
        wrapper.mkdir()
        (wrapper / "conan").write_text(f'#!/bin/sh\nprintf "%s\\n" "$@" > "{calls}"\nexec "{real}" "$@"\n')
        (wrapper / "conan").chmod(0o755)
        recording = env | {"PATH": f"{wrapper}{os.pathsep}{env['PATH']}"}
        setup([anpcx, "build"], app)
        subprocess.run([anpcx, "sync", "--refresh"], cwd=app, env=recording, check=True, capture_output=True,
                       timeout=1800)
        arguments = [a for a in calls.read_text().splitlines() if not a.startswith(("--output-folder=", "--lockfile-out="))]
        conan = ["conan", *arguments, "--lockfile-out=" + str(work / "direct.lock")]
        setup(conan + ["--output-folder=" + str(work / "direct")], app)
        setup([anpcx, "sync"], other)
        setup([anpcx, "run", "with_fmt.cpp", "--with", "fmt@12.1.0"])
        setup([anpcx, "run", "plain.cpp"])
        native = work / "native"
        (native / "src").mkdir(parents=True)
        (native / "anpcx.toml").write_text('[project]\nname = "native"\n')
        (native / "src/main.cpp").write_text(PLAIN)
        setup([anpcx, "build"], native)
        build = app / ".anpcx/build/default"
        if not build.is_dir():
            build = next((app / ".anpcx/build").iterdir())

        def forget():  # make `other` look like a project anpcx has never seen
            shutil.rmtree(other / ".anpcx", ignore_errors=True)
            (other / "anpcx.lock").unlink(missing_ok=True)
            shutil.rmtree(work / "direct-other", ignore_errors=True)

        # name, command, directory, preparation
        scenarios = [
            ("startup: anpcx --version", [anpcx, "--version"], work, None),
            ("no-op build: ninja", ["ninja", "-C", str(build)], app, None),
            ("no-op build: cmake --build", ["cmake", "--build", str(build)], app, None),
            ("no-op build: anpcx build", [anpcx, "build"], app, None),
            ("no-op build: anpcx.toml project", [anpcx, "build"], native, None),
            ("unchanged deps: conan install", conan + ["--output-folder=" + str(work / "direct")], app, None),
            ("unchanged deps: anpcx sync", [anpcx, "sync"], app, None),
            ("new project, cached deps: conan install", conan + ["--output-folder=" + str(work / "direct-other")],
             other, forget),
            ("new project, cached deps: anpcx sync", [anpcx, "sync"], other, forget),
            ("cached single file: anpcx run", [anpcx, "run", "plain.cpp"], work, None),
            ("cached single file with fmt: anpcx run", [anpcx, "run", "with_fmt.cpp", "--with", "fmt@12.1.0"], work,
             None),
        ]
        samples = {name: [] for name, *_ in scenarios}
        order = [s for s in scenarios for _ in range(options.runs)]
        seed = random.randrange(2**32)
        random.Random(seed).shuffle(order)  # interleaved, so drift hits every scenario alike
        with open(work / "output.log", "w") as log:
            for name, command, cwd, prepare in order:
                if prepare:
                    prepare()
                samples[name].append(measure(command, cwd, env, log))

        system = {"darwin": "macos", "win32": "windows"}.get(sys.platform, "linux")
        report = {
            "date": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
            "machine": {"os": platform.platform(), "arch": platform.machine(), "cpus": os.cpu_count(),
                        "load_average_after": os.getloadavg()},
            "tools": {tool: version(tool) for tool in ("conan", "cmake", "ninja", "ccache", "c++")},
            "anpcx": version(anpcx), "source": source(), "cache_state": "warm; private Conan, ccache and anpcx caches",
            "order_seed": seed,
            "summary": {name: summarise(values) for name, values in samples.items()},
            "samples": samples,
        }
        directory = options.results / system
        directory.mkdir(parents=True, exist_ok=True)
        output = directory / (report["date"].replace(":", "") + ".json")
        output.write_text(json.dumps(report, indent=1) + "\n")

    print("| Scenario | median ms | p90 ms | p95 ms | min | max | peak RSS MiB | runs | failed |")
    print("|---|---|---|---|---|---|---|---|---|")
    for name, s in report["summary"].items():
        if s["runs"]:
            p95 = "-" if s["p95_ms"] is None else f"{s['p95_ms']:.1f}"
            print(f"| {name} | {s['median_ms']:.1f} | {s['p90_ms']:.1f} | {p95} | {s['min_ms']:.1f} |"
                  f" {s['max_ms']:.1f} | {s['median_peak_rss_kib'] / 1024:.0f} | {s['runs']} | {s['failed']} |")
        else:
            print(f"| {name} | - | - | - | - | - | - | 0 | {s['failed']} |")
    print(f"\nraw samples: {output}")
    return 1 if any(s["failed"] for s in report["summary"].values()) else 0


if __name__ == "__main__":
    sys.exit(main())
