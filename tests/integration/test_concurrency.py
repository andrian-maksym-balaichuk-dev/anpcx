"""Independent anpcx processes sharing one project and one cache."""
import concurrent.futures
import os
import subprocess

import pytest

SOURCE = '#include <cstdio>\nint main() { std::puts("shared"); }\n'


def test_many_processes_compile_and_run_one_file(anpcx, tmp_path):
    (tmp_path / "one.cpp").write_text(SOURCE)
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        results = list(pool.map(lambda _: anpcx("run", "one.cpp"), range(8)))
    assert [(r.returncode, r.stdout) for r in results] == [(0, "shared\n")] * 8, results[0].stderr
    assert not list((tmp_path / "cache").rglob("*.tmp*"))


def test_many_processes_build_one_project(anpcx, tmp_path):
    assert anpcx("init", "app").returncode == 0
    with concurrent.futures.ThreadPoolExecutor(6) as pool:
        results = list(pool.map(lambda _: anpcx("build", cwd=tmp_path / "app"), range(6)))
    assert all(r.returncode == 0 for r in results), [r.stderr for r in results]


@pytest.mark.parametrize("command", [("cache", "clean"), ("clean",)])
def test_cleaning_waits_for_a_process_that_is_using_the_files(executable, environment, anpcx, tmp_path, command):
    fcntl = pytest.importorskip("fcntl")  # anpcx's own lock primitive on POSIX
    assert anpcx("init", "app").returncode == 0
    project = tmp_path / "app"
    assert anpcx("build", cwd=project).returncode == 0
    lock = tmp_path / "cache/use.lock" if command[0] == "cache" else project / ".anpcx/lock"
    lock.parent.mkdir(parents=True, exist_ok=True)
    with open(lock, "a") as held:
        fcntl.flock(held, fcntl.LOCK_SH)
        process = subprocess.Popen([executable, *command], cwd=project, env=environment, stdout=subprocess.DEVNULL)
        try:
            with pytest.raises(subprocess.TimeoutExpired):
                process.wait(timeout=1)
            fcntl.flock(held, fcntl.LOCK_UN)
            assert process.wait(timeout=60) == 0
        finally:
            process.kill()
            process.wait()


# Fails when two copies of it run at once, as Conan's cache is not safe for that.
FAKE_CONAN = """#!/bin/sh
for argument in "$@"; do
  case "$argument" in
    --output-folder=*) out=${argument#*=} ;;
    --lockfile-out=*) lock=${argument#*=} ;;
  esac
done
mkdir "$CONAN_HOME/busy" || { echo "conan ran concurrently" >&2; exit 1; }
sleep 0.5
rmdir "$CONAN_HOME/busy"
echo '{}' > "$lock"
[ "$1" = lock ] && exit 0
mkdir -p "$out" && touch "$out/conan_toolchain.cmake" "$out/conandeps.mk"
echo '{"graph":{"nodes":{"0":{"ref":"conanfile","package_folder":null,"dependencies":{}}}}}'
"""


@pytest.mark.skipif(os.name == "nt", reason="the stand-in Conan is a POSIX shell script")
def test_conan_never_runs_twice_at_once(anpcx, environment, tmp_path):
    tool = tmp_path / "tools/conan"
    tool.parent.mkdir()
    tool.write_text(FAKE_CONAN)
    tool.chmod(0o755)
    (tmp_path / "conan/profiles").mkdir(parents=True)
    (tmp_path / "conan/profiles/default").write_text("[settings]\n")
    projects = [tmp_path / f"p{i}" for i in range(4)]
    for index, project in enumerate(projects):
        project.mkdir()
        (project / "conanfile.txt").write_text(f"[requires]\ndemo/{index}.0\n")
        (project / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(p NONE)\n")
    extra = {"CONAN_HOME": str(tmp_path / "conan"), "PATH": f"{tool.parent}:{environment['PATH']}"}
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        results = list(pool.map(lambda project: anpcx("sync", cwd=project, **extra), projects))
    assert [r.returncode for r in results] == [0] * 4, [r.stderr for r in results]


WAITS = """#include <cstdio>
#include <filesystem>
#include <thread>
int main(int, char** argv) {
    std::puts("started"); std::fflush(stdout);
    while (!std::filesystem::exists("go")) std::this_thread::sleep_for(std::chrono::milliseconds(20));
    return std::filesystem::exists(argv[0]) ? 0 : 9;
}
"""


def test_cache_clean_waits_for_a_running_script(executable, environment, tmp_path):
    (tmp_path / "waits.cpp").write_text(WAITS)
    options = {"cwd": tmp_path, "env": environment, "stdout": subprocess.PIPE, "text": True}
    with subprocess.Popen([executable, "run", "waits.cpp"], **options) as running:
        try:
            assert running.stdout.readline() == "started\n"
            with subprocess.Popen([executable, "cache", "clean"], **options) as cleaning:
                try:
                    with pytest.raises(subprocess.TimeoutExpired):
                        cleaning.wait(timeout=1)
                    (tmp_path / "go").touch()
                    assert running.wait(timeout=60) == 0
                    assert cleaning.wait(timeout=60) == 0
                finally:
                    cleaning.kill()
        finally:
            running.kill()


def test_parallel_adds_keep_every_dependency(anpcx, tmp_path):
    assert anpcx("init", "app").returncode == 0
    names = [f"package{i}" for i in range(16)]
    with concurrent.futures.ThreadPoolExecutor(len(names)) as pool:
        results = list(pool.map(lambda name: anpcx("add", name, cwd=tmp_path / "app"), names))
    assert all(r.returncode == 0 for r in results), [r.stderr for r in results]
    manifest = (tmp_path / "app/anpcx.toml").read_text()
    assert [name for name in names if f"{name} = " not in manifest] == []
