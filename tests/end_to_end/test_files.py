"""anpcx.toml projects, single files and unusual directories."""
import os
import subprocess

import pytest


def test_a_new_project_runs_and_is_not_overwritten(ok, tmp_path):
    ok("init", "hello")
    assert "Hello from hello" in ok("run", cwd=tmp_path / "hello")
    ok("init", code=3, cwd=tmp_path / "hello")


def test_a_single_file_follows_its_headers(ok, tmp_path):
    (tmp_path / "one.cpp").write_text(
        '#include <cstdio>\n#include "v.h"\n'
        'int main(int c, char** v) { std::printf("%d %s\\n", V, c > 1 ? v[1] : "-"); return V; }\n')
    (tmp_path / "v.h").write_text("#define V 0\n")

    assert "0 arg" in ok("run", "one.cpp", "--", "arg")
    ok("run", "one.cpp")

    (tmp_path / "v.h").write_text("#define V 7\n")
    ok("run", "one.cpp", code=7)  # a local header edit rebuilds; the exit code passes through
    assert not (tmp_path / ".anpcx").exists(), "nothing is written beside the file"


def test_single_file_options(anpcx, ok, tmp_path):
    (tmp_path / "c.c").write_text("int main(void) { return 0; }\n")
    ok("run", "c.c")

    (tmp_path / "std.cpp").write_text(
        "#include <cstdio>\n// /// script\n// [project]\n// standard = 20\n// ///\n"
        'int main() { std::printf("%ld %d\\n", __cplusplus / 100, X); }\n')
    for value in ("5", "6"):
        result = anpcx("run", "std.cpp", f"-DX={value}")
        # MSVC reports an old __cplusplus unless asked, but anpcx does not support it yet.
        assert result.stdout == f"2020 {value}\n", result.stderr

    (tmp_path / "a.cpp").write_text("#include <cassert>\nint main() { assert(false); }\n")
    ok("run", "a.cpp", "--release")  # NDEBUG is defined

    (tmp_path / "bad.cpp").write_text("int main( {\n")
    ok("run", "bad.cpp", code=1)


@pytest.mark.skipif(os.name == "nt" or (hasattr(os, "geteuid") and os.geteuid() == 0),
                    reason="needs directory permissions that are enforced")
def test_a_read_only_repository_is_built_elsewhere(ok, project):
    """A CMake repository you do not own: state goes to the user cache and nothing is written to it."""
    directories = [project, *(path for path in project.rglob("*") if path.is_dir())]
    try:
        for directory in directories:
            directory.chmod(0o555)
        assert "sum=6" in ok("run", cwd=project)
        assert not (project / ".anpcx").exists()
    finally:
        for directory in directories:
            directory.chmod(0o755)


@pytest.mark.skipif(os.name == "nt", reason="Windows cannot remove a working directory")
def test_a_vanished_working_directory_is_an_error_not_a_crash(executable, environment, tmp_path):
    gone = tmp_path / "gone"
    gone.mkdir()

    result = subprocess.run([executable, "build"], cwd=gone, env=environment, preexec_fn=lambda: os.rmdir(gone),
                            capture_output=True, text=True, timeout=60)

    assert result.returncode == 3, result.stderr
