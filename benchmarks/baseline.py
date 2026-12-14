#!/usr/bin/env python3
"""Build one commit into out/baselines/<sha>/ with what is needed to tell later what was measured.

usage: benchmarks/baseline.py <commit> [--preset dist-macos]
The source comes from `git archive`, so uncommitted files never take part.
"""
import argparse
import datetime
import hashlib
import json
import os
import pathlib
import platform
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parent.parent
HOST_PRESET = {"darwin": "dist-macos", "win32": "dist-windows"}.get(sys.platform, "dist-linux")
EXECUTABLE = "anpcx.exe" if sys.platform == "win32" else "anpcx"


def sha256(path):
    return hashlib.sha256(pathlib.Path(path).read_bytes()).hexdigest()


def first_line(*command):
    return subprocess.run(command, capture_output=True, text=True, check=True).stdout.splitlines()[0]


def cpu():
    if sys.platform == "darwin":
        return first_line("sysctl", "-n", "machdep.cpu.brand_string")
    return platform.processor() or platform.machine()


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("commit")
    parser.add_argument("--preset", default=HOST_PRESET)
    options = parser.parse_args()

    commit = first_line("git", "-C", str(ROOT), "rev-parse", "--verify", options.commit + "^{commit}")
    directory = ROOT / "out" / "baselines" / commit[:10]
    if (directory / "baseline.json").exists():
        print(f"already built: {directory / EXECUTABLE}")
        return 0
    source = directory / "source"
    source.mkdir(parents=True, exist_ok=True)
    archive = directory / "source.tar"
    subprocess.run(["git", "-C", str(ROOT), "archive", "--output", str(archive), commit], check=True)
    shutil.unpack_archive(archive, source)

    env = {k: v for k, v in os.environ.items() if k not in ("CFLAGS", "CXXFLAGS", "LDFLAGS", "CMAKE_GENERATOR")}
    for step in (["cmake", "--preset", options.preset], ["cmake", "--build", "--preset", options.preset]):
        subprocess.run(step, cwd=source, env=env, check=True)
    build = source / "out" / "dist"
    shutil.copy2(build / "bin" / EXECUTABLE, directory / EXECUTABLE)

    cache = dict(line.split("=", 1) for line in (build / "CMakeCache.txt").read_text().splitlines()
                 if line.startswith("CMAKE_") and "=" in line)
    compiler = next((v for k, v in cache.items() if k.startswith("CMAKE_CXX_COMPILER:")), "c++")
    manifest = {
        "date": datetime.datetime.now(datetime.timezone.utc).isoformat(timespec="seconds"),
        "commit": commit,
        "dirty": False,
        "preset": options.preset,
        "binary_sha256": sha256(directory / EXECUTABLE),
        "source_sha256": sha256(archive),
        "compiler": first_line(compiler, "--version"),
        "options": {k: v for k, v in cache.items() if "FLAGS" in k and "ADVANCED" not in k and v},
        "tools": {tool: first_line(tool, "--version") for tool in ("cmake", "ninja")},
        "os": platform.platform(),
        "arch": platform.machine(),
        "cpu": cpu(),
    }
    (directory / "baseline.json").write_text(json.dumps(manifest, indent=1) + "\n")
    print(f"built: {directory / EXECUTABLE}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
