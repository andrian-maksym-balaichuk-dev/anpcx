"""An existing CMake project, driven by the real CMake and compiler. No network."""
import json
import os
import shutil
import subprocess

import pytest
from conftest import git

def replace(path, old, new):
    text = path.read_text()
    assert old in text
    path.write_text(text.replace(old, new))


def test_build_run_and_test(anpcx, ok, project):
    assert "(configure " in ok("build", cwd=project / "lib"), "the root is found from a subdirectory"

    again = ok("build", cwd=project)
    assert "configure skipped" in again
    if shutil.which("ninja"):
        assert "0 steps" in again
    assert "sum=6" in ok("run", cwd=project)
    ok("build", "--target", "st", "-j", "2", cwd=project)
    ok("build", "--target", "nope", code=1, cwd=project)
    assert anpcx("run", cwd=project).stdout == "sum=6\n", "stdout is only the program's"
    ok("test", cwd=project)
    assert git(project, "status", "--porcelain") == ""


def test_edits_and_flags_reach_the_build(anpcx, ok, project):
    ok("build", cwd=project)

    replace(project / "include/h.hpp", "return 3", "return 4")
    assert "sum=7" in ok("run", cwd=project)

    with (project / "CMakeLists.txt").open("a") as lists:
        lists.write("target_compile_definitions(app PRIVATE EXTRA=100)\n")
    replace(project / "main.cpp", "+ hdr()", "+ hdr() + EXTRA")
    assert anpcx("run", cwd=project).stdout == "sum=107\n"
    git(project, "checkout", "-q", ".")

    cache = project / ".anpcx/build/default/CMakeCache.txt"

    def has_flag():
        return any(line.startswith("CMAKE_CXX_FLAGS:") and "-DFOO" in line for line in cache.read_text().splitlines())

    ok("build", cwd=project, CXXFLAGS="-DFOO")
    assert has_flag()
    ok("build", cwd=project)
    assert not has_flag()


@pytest.mark.skipif(not shutil.which("ccache"), reason="ccache is not installed")
@pytest.mark.skipif(os.environ.get("CXX") == "clang-cl",
                    reason="CMake passes clang-cl -clang:-MF, which ccache refuses since 4.14.1")
def test_a_clean_rebuild_is_served_from_the_compiler_cache(ok, project):
    # With cl, CMake's Debug default passes /Zi, which ccache does not cache.
    ok("build", "--release", cwd=project)
    ok("clean", cwd=project)
    assert "ccache 3 hit / 0 miss" in ok("build", "--release", cwd=project)


def test_reports(anpcx, ok, project):
    ok("build", cwd=project)

    report = anpcx("build", "--json", cwd=project)
    assert report.returncode == 0, report.stderr
    json.loads(report.stdout)
    ok("profile", "build", cwd=project)
    assert '"kind": "cmake"' in ok("inspect", "--json", cwd=project)


def test_a_users_own_build_directory_is_used_never_wiped(ok, environment, project, tmp_path):
    mine = tmp_path / "mine"
    subprocess.run(["cmake", "-S", str(project), "-B", str(mine), "-DMINE=keep"], env=environment, check=True,
                   capture_output=True)

    ok("build", "--build-dir", str(mine), cwd=project)

    assert any(line.startswith("MINE:") and line.endswith("=keep")
               for line in (mine / "CMakeCache.txt").read_text().splitlines())


def test_failures_have_their_own_exit_codes(ok, project, tmp_path):
    (project / "main.cpp").write_text("int main() { return oops; }\n")
    ok("build", code=1, cwd=project)
    ok("build", "--nope", code=2, cwd=project)
    ok("self", "rollback", code=3, cwd=project)
    (tmp_path / "empty").mkdir()
    ok("build", code=3, cwd=tmp_path / "empty")
