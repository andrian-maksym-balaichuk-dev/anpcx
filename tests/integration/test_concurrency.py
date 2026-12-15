"""Independent anpcx processes sharing one project and one cache."""
import concurrent.futures
import os
import platform
import shutil
import signal
import subprocess
import time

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


@pytest.mark.parametrize("command", [("cache", "clean", "--wait"), ("clean",)])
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


def test_cache_clean_keeps_a_running_script_and_does_not_wait(executable, environment, tmp_path):
    (tmp_path / "waits.cpp").write_text(WAITS)
    options = {"cwd": tmp_path, "env": environment, "stdout": subprocess.PIPE, "text": True}
    with subprocess.Popen([executable, "run", "waits.cpp"], **options) as running:
        try:
            assert running.stdout.readline() == "started\n"
            cleaned = subprocess.run([executable, "cache", "clean"], timeout=60, check=True, **options)
            assert "kept 1 in use" in cleaned.stdout
            (tmp_path / "go").touch()
            assert running.wait(timeout=60) == 0  # its binary was still there
            after = subprocess.run([executable, "cache", "clean"], timeout=60, check=True, **options)
            assert "in use" not in after.stdout
        finally:
            running.kill()


@pytest.mark.skipif(os.name != "nt", reason="elsewhere the tools outlive anpcx and keep its locks")
def test_a_killed_anpcx_takes_its_tools_with_it(executable, environment, tmp_path):
    (tmp_path / "waits.cpp").write_text(WAITS)
    with subprocess.Popen([executable, "run", "waits.cpp"], cwd=tmp_path, env=environment, stdout=subprocess.PIPE,
                          text=True) as running:
        assert running.stdout.readline() == "started\n"
        running.kill()
        # The program holds the other end of the pipe until it ends.
        assert running.communicate(timeout=30)[0] == ""


def test_parallel_adds_keep_every_dependency(anpcx, tmp_path):
    assert anpcx("init", "app").returncode == 0
    names = [f"package{i}" for i in range(16)]
    with concurrent.futures.ThreadPoolExecutor(len(names)) as pool:
        results = list(pool.map(lambda name: anpcx("add", name, "--no-sync", cwd=tmp_path / "app"), names))
    assert all(r.returncode == 0 for r in results), [r.stderr for r in results]
    manifest = (tmp_path / "app/anpcx.toml").read_text()
    assert [name for name in names if f"{name} = " not in manifest] == []


# Stands in for a tool: says that it started, then waits for a file named "go".
SLOW = """#!/bin/sh
case " $* " in *" {trigger} "*) touch "{root}/started"; while [ ! -e "{root}/go" ]; do sleep 0.05; done ;; esac
{then}
"""


def wait_for(path):
    deadline = time.monotonic() + 60
    while not path.exists():
        assert time.monotonic() < deadline, f"{path} never appeared"
        time.sleep(0.02)


def slow_tool(tmp_path, name, trigger, then):
    tool = tmp_path / "tools" / name
    tool.parent.mkdir(exist_ok=True)
    tool.write_text(SLOW.format(trigger=trigger, root=tmp_path, then=then))
    tool.chmod(0o755)
    return tool


@pytest.mark.skipif(os.name == "nt", reason="the stand-in compiler is a shell script; Windows ends the tools with anpcx")
def test_cache_clean_waits_for_the_compiler_of_a_killed_anpcx(executable, environment, anpcx, tmp_path):
    (tmp_path / "one.cpp").write_text(SOURCE)
    compiler = slow_tool(tmp_path, "slow-c++", "-c", 'exec c++ "$@"')
    slow = environment | {"CXX": str(compiler)}
    killed = subprocess.Popen([executable, "run", "--no-cache", "one.cpp"], cwd=tmp_path, env=slow,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    wait_for(tmp_path / "started")
    killed.send_signal(signal.SIGKILL)
    killed.wait()
    with subprocess.Popen([executable, "cache", "clean", "--wait"], cwd=tmp_path, env=environment,
                          stdout=subprocess.DEVNULL) as cleaning:
        try:
            with pytest.raises(subprocess.TimeoutExpired):
                cleaning.wait(timeout=1)
            (tmp_path / "go").touch()
            assert cleaning.wait(timeout=60) == 0
        finally:
            cleaning.kill()
    result = anpcx("run", "--no-cache", "one.cpp", CXX=str(compiler))
    assert (result.returncode, result.stdout) == (0, "shared\n"), result.stderr
    assert not list((tmp_path / "cache").rglob("*.tmp*"))


@pytest.mark.skipif(os.name == "nt", reason="the stand-in Conan is a POSIX shell script")
def test_an_install_starts_over_after_anpcx_was_killed(executable, environment, anpcx, tmp_path):
    conan = slow_tool(tmp_path, "conan", "install", FAKE_CONAN.removeprefix("#!/bin/sh\n"))
    (tmp_path / "conan/profiles").mkdir(parents=True)
    (tmp_path / "conan/profiles/default").write_text("[settings]\n")
    (tmp_path / "conanfile.txt").write_text("[requires]\ndemo/1.0\n")
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(p NONE)\n")
    extra = {"CONAN_HOME": str(tmp_path / "conan"), "PATH": f"{conan.parent}:{environment['PATH']}"}
    killed = subprocess.Popen([executable, "sync"], cwd=tmp_path, env=environment | extra,
                              stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    wait_for(tmp_path / "started")
    killed.send_signal(signal.SIGKILL)
    killed.wait()
    (tmp_path / "go").touch()
    result = anpcx("sync", **extra)
    assert result.returncode == 0, result.stderr
    generated = tmp_path / "cache/envs/generators"
    assert len(list(generated.iterdir())) == 1, "the interrupted environment was not replaced"


def test_cache_clean_returns_at_once_while_builds_use_the_cache(anpcx, tmp_path):
    fcntl = pytest.importorskip("fcntl")
    (tmp_path / "one.cpp").write_text(SOURCE)
    assert anpcx("run", "one.cpp").returncode == 0
    with open(tmp_path / "cache/use.lock", "a") as held:
        fcntl.flock(held, fcntl.LOCK_SH)

        result = anpcx("cache", "clean")

    assert result.returncode == 0 and "nothing removed" in result.stdout, result.stderr
    assert list((tmp_path / "cache/scripts").iterdir())


def test_a_killed_programs_entry_is_cleaned_next_time(executable, environment, tmp_path):
    pytest.importorskip("fcntl")
    (tmp_path / "wait.cpp").write_text(
        '#include <chrono>\n#include <cstdio>\n#include <thread>\n'
        'int main() { std::puts("up"); std::fflush(stdout); std::this_thread::sleep_for(std::chrono::seconds(60)); }\n')
    options = {"cwd": tmp_path, "env": environment}
    with subprocess.Popen([executable, "run", "wait.cpp"], stdout=subprocess.PIPE, text=True, **options,
                          start_new_session=True) as running:
        assert running.stdout.readline() == "up\n"
        kept = subprocess.run([executable, "cache", "clean"], capture_output=True, text=True, timeout=60, **options)
        os.killpg(running.pid, signal.SIGKILL)
        running.wait(timeout=60)

    again = subprocess.run([executable, "cache", "clean"], capture_output=True, text=True, timeout=60, **options)

    assert "kept 1 in use" in kept.stdout, kept.stdout
    assert "kept" not in again.stdout and not (tmp_path / "cache/scripts").exists(), again.stdout


PACKAGE = """from conan import ConanFile


class Demo(ConanFile):
    name = "demo"
    version = "1.0"

    def package_info(self):
        self.cpp_info.defines = ["DEMO"]
"""


@pytest.mark.skipif(not shutil.which("conan"), reason="Conan is not installed")
def test_conan_homes_stay_whole_under_concurrent_processes(anpcx, environment, tmp_path):
    # anpcx and `anpcx conan` share one home; a conan started by hand has its own. Nothing is downloaded.
    shared, own = tmp_path / "shared", tmp_path / "own"
    (tmp_path / "pkg").mkdir()
    (tmp_path / "pkg/conanfile.py").write_text(PACKAGE)
    # No compiler in the profile, so that whichever CC and CXX name will do.
    system = {"Darwin": "Macos"}.get(platform.system(), platform.system())
    arch = "armv8" if platform.machine().lower() in ("arm64", "aarch64") else "x86_64"
    profile = f"[settings]\nos={system}\narch={arch}\n"
    for home in (shared, own):
        (home / "profiles").mkdir(parents=True)
        (home / "profiles/default").write_text(profile)
        for command in (("remote", "remove", "*"), ("export", str(tmp_path / "pkg"))):
            subprocess.run(["conan", *command], env=environment | {"CONAN_HOME": str(home)}, check=True,
                           capture_output=True)
    projects = [tmp_path / f"p{i}" for i in range(2)]
    for project in projects:
        project.mkdir()
        (project / "conanfile.txt").write_text("[requires]\ndemo/1.0\n[generators]\nCMakeDeps\nCMakeToolchain\n")
        (project / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(p NONE)\n")
    install = ("install", "--requires=demo/1.0", "--build=missing")
    with concurrent.futures.ThreadPoolExecutor(4) as pool:
        results = [pool.submit(anpcx, "sync", cwd=project, CONAN_HOME=str(shared)) for project in projects]
        results.append(pool.submit(anpcx, "conan", *install, CONAN_HOME=str(shared)))
        results.append(pool.submit(subprocess.run, ["conan", *install], env=environment | {"CONAN_HOME": str(own)},
                                   cwd=tmp_path, capture_output=True, text=True))
        results = [result.result() for result in results]
    assert [r.returncode for r in results] == [0] * 4, [r.stderr for r in results]
    for home in (shared, own):
        check = subprocess.run(["conan", "cache", "check-integrity", "*"], env=environment | {"CONAN_HOME": str(home)},
                               capture_output=True, text=True)
        assert check.returncode == 0, check.stderr
