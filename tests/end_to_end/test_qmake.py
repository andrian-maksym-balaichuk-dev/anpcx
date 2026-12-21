"""qmake projects: the Makefile is written and built in a directory of anpcx."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(
    not (shutil.which("make") and (shutil.which("qmake") or shutil.which("qmake6"))), reason="needs qmake and make")

PRO = "CONFIG += console testcase\nCONFIG -= app_bundle qt\nTARGET = app\nSOURCES += main.cpp\n"
MAIN = """#include <cstdio>
#ifndef GREETING
#define GREETING 1
#endif
int main() { std::printf("from qmake %d\\n", GREETING); return 0; }
"""


@pytest.fixture
def project(tmp_path):
    (tmp_path / "demo.pro").write_text(PRO)
    (tmp_path / "main.cpp").write_text(MAIN)
    return tmp_path


def test_a_qmake_project_builds_runs_and_tests_outside_its_sources(ok, project):
    # Given a .pro file and a source
    # When it is built, run and tested
    ok("build", cwd=project)
    ran = ok("run", cwd=project)
    tested = ok("test", cwd=project)

    # Then qmake and make did the work, and the sources stay clean
    assert "from qmake 1" in ran and "from qmake 1" in tested
    assert not (project / "Makefile").exists() and not (project / "main.o").exists()


def test_a_changed_definition_rebuilds(ok, project):
    # Given a built project
    ok("build", cwd=project)

    # When a definition is added
    ran = ok("run", "-DDEFINES+=GREETING=2", cwd=project)

    # Then the program was compiled with it
    assert "from qmake 2" in ran


def test_a_project_without_tests_is_not_reported_as_passing(ok, project):
    # Given no testcase
    (project / "demo.pro").write_text(PRO.replace(" testcase", ""))

    # When tested
    refused = ok("test", code=3, cwd=project)

    # Then anpcx says there is nothing to run
    assert "has no tests" in refused


def test_a_failing_compile_fails_the_build(ok, project):
    # Given a source that does not compile
    (project / "main.cpp").write_text("int main( {\n")

    # When built
    output = ok("build", code=1, cwd=project)

    # Then anpcx says so
    assert "build failed" in output


def test_a_makefile_of_the_users_is_not_overwritten(ok, project):
    # Given a build directory with a hand-written Makefile
    (project / "out").mkdir()
    (project / "out" / "Makefile").write_text("all:\n")

    # When qmake is pointed at it
    refused = ok("build", "--build-dir", "out", code=2, cwd=project)

    # Then the file stays
    assert "did not write" in refused
    assert (project / "out" / "Makefile").read_text() == "all:\n"
