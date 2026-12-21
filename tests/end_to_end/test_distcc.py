"""distcc as the compiler launcher, compiling on this machine."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not (shutil.which("distcc") and shutil.which("cmake")), reason="needs distcc")


@pytest.fixture
def project(tmp_path):
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.20)\nproject(d CXX)\nadd_executable(app main.cpp)\n")
    (tmp_path / "main.cpp").write_text("int main() { return 0; }\n")
    return tmp_path


def test_distcc_compiles_when_it_is_named(ok, project):
    # Given distcc with this machine as its only host
    # When the build names it
    ok("build", "--compiler-cache", "distcc", cwd=project, DISTCC_HOSTS="localhost", DISTCC_VERBOSE="1")

    # Then CMake was given it as the launcher
    cache = next((project / ".anpcx").rglob("CMakeCache.txt")).parent
    rules = "".join(path.read_text() for path in cache.rglob("*.ninja"))
    assert "bin/distcc " in rules


def test_distcc_is_not_chosen_by_itself(ok, project):
    # When no cache is named
    ok("build", cwd=project)

    # Then distcc takes no part
    cache = next((project / ".anpcx").rglob("CMakeCache.txt")).parent
    assert "bin/distcc " not in "".join(path.read_text() for path in cache.rglob("*.ninja"))
