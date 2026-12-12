#!/usr/bin/env python3
"""Build anpcx and run its tests in Linux containers. Logs go to --results."""
import argparse
import concurrent.futures
import os
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
COMPILERS = {
    "ubuntu": ["g++-14", "clang++-19"],
    "debian": ["g++-14", "clang++"],
    "fedora": ["g++", "clang++"],
    "alpine": ["g++", "clang++"],
}
# The source is mounted read-only; everything is written inside the container.
TEST = ("cmake -S /src -B /tmp/build -G Ninja -DCMAKE_BUILD_TYPE=Release -DANPCX_BUILD_TESTS=ON"
        " -DANPCX_WARNINGS_AS_ERRORS=ON -DANPCX_BUILD_BENCHMARKS=OFF"
        " && cmake --build /tmp/build -j \"$JOBS\" && ctest --test-dir /tmp/build -j \"$JOBS\" --output-on-failure")


def run(log, command):
    log.write(f"$ {' '.join(command)}\n")
    log.flush()
    return subprocess.run(command, stdout=log, stderr=subprocess.STDOUT, timeout=3600).returncode


def test(distro, arch, jobs, results):
    image = f"anpcx-test-{distro}-{arch}"
    platform = ["--platform", f"linux/{arch}"]
    outcomes = []
    with open(results / f"{distro}-{arch}-image.log", "w") as log:
        dockerfile = ROOT / "tools/docker" / f"{distro}.Dockerfile"
        if run(log, ["docker", "build", *platform, "-t", image, "-f", str(dockerfile), str(ROOT / "tools/docker")]):
            return [(distro, arch, "image", False)]
    for compiler in COMPILERS[distro]:
        with open(results / f"{distro}-{arch}-{compiler}.log", "w") as log:
            code = run(log, ["docker", "run", "--rm", *platform, "--network=none", "-v", f"{ROOT}:/src:ro",
                             "-e", f"CXX={compiler}", "-e", f"JOBS={jobs}", image, "sh", "-c", TEST])
        outcomes.append((distro, arch, compiler, code == 0))
    return outcomes


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("distros", nargs="*", help="default: all")
    parser.add_argument("--arch", default="arm64" if os.uname().machine in ("arm64", "aarch64") else "amd64")
    parser.add_argument("--parallel", type=int, default=2, help="containers at once")
    parser.add_argument("--jobs", type=int, default=0, help="per container; default shares the CPUs")
    parser.add_argument("--results", type=pathlib.Path, default=ROOT / "out/test-results")
    options = parser.parse_args()
    unknown = set(options.distros) - set(COMPILERS)
    if unknown:
        parser.error(f"unknown distro: {', '.join(sorted(unknown))}")
    options.results.mkdir(parents=True, exist_ok=True)
    jobs = options.jobs or max(1, (os.cpu_count() or 2) // options.parallel)
    with concurrent.futures.ThreadPoolExecutor(options.parallel) as pool:
        futures = [pool.submit(test, distro, options.arch, jobs, options.results)
                   for distro in options.distros or COMPILERS]
        outcomes = [outcome for future in futures for outcome in future.result()]
    for distro, arch, compiler, passed in outcomes:
        print(f"{'PASS' if passed else 'FAIL'}  {distro:8} {arch:6} {compiler}")
    return 0 if all(passed for *_, passed in outcomes) else 1


if __name__ == "__main__":
    sys.exit(main())
