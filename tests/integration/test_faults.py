"""Writes that fail part of the way: a full disk, stood in for by a file size limit, and directories without permission.

What was there before stays usable, and the same command works once the fault is gone."""
import os
import signal
import subprocess

import pytest

resource = pytest.importorskip("resource")  # POSIX only

PROGRAM = '#include <cstdio>\nint main() { std::puts("%s"); }\n'


def limited(executable, environment, arguments, cwd, size):
    """Runs anpcx, and everything it starts, unable to write a file larger than `size` bytes."""
    def limit():
        signal.signal(signal.SIGXFSZ, signal.SIG_IGN)  # the write fails, as on a full disk
        resource.setrlimit(resource.RLIMIT_FSIZE, (size, size))
    return subprocess.run([executable, *arguments], cwd=cwd, env=environment, preexec_fn=limit, capture_output=True,
                          text=True, timeout=120)


def leftovers(directory):
    return [path for path in directory.rglob("*") if ".tmp" in path.name]


def test_a_full_disk_leaves_the_project_file_as_it_was(executable, environment, ok, tmp_path):
    ok("init", "app")
    project = tmp_path / "app"
    ok("add", "fmt", "--no-sync", cwd=project)
    before = (project / "anpcx.toml").read_text()
    result = limited(executable, environment, ["add", "zlib", "--no-sync"], project, 8)
    assert result.returncode != 0 and "anpcx: error:" in result.stderr, result.stderr
    assert (project / "anpcx.toml").read_text() == before
    assert not leftovers(project)
    ok("add", "zlib", "--no-sync", cwd=project)


@pytest.mark.parametrize("size", [0, 64, 4096])
def test_a_full_disk_during_a_build_leaves_no_broken_entry(executable, environment, ok, tmp_path, size):
    (tmp_path / "one.cpp").write_text(PROGRAM % "first")
    assert "first" in ok("run", "one.cpp")
    (tmp_path / "one.cpp").write_text(PROGRAM % "second")
    assert limited(executable, environment, ["run", "one.cpp"], tmp_path, size).returncode != 0
    assert "second" in ok("run", "one.cpp")


@pytest.mark.skipif(os.name != "nt" and os.geteuid() == 0, reason="root writes everywhere")
def test_missing_permissions_fail_and_change_nothing(anpcx, ok, tmp_path):
    ok("init", "app")
    project = tmp_path / "app"
    ok("build", cwd=project)
    before = (project / "anpcx.toml").read_text()
    project.chmod(0o555)
    try:
        result = anpcx("add", "fmt", "--no-sync", cwd=project)
        assert result.returncode != 0 and "anpcx: error:" in result.stderr, result.stderr
    finally:
        project.chmod(0o755)
    assert (project / "anpcx.toml").read_text() == before
    ok("run", cwd=project)

    (tmp_path / "locked").mkdir(mode=0o555)
    (tmp_path / "one.cpp").write_text(PROGRAM % "shared")
    result = anpcx("run", "one.cpp", ANPCX_CACHE_DIR=str(tmp_path / "locked/cache"))
    assert result.returncode != 0 and "anpcx: error:" in result.stderr, result.stderr
    assert "shared" in ok("run", "one.cpp")
