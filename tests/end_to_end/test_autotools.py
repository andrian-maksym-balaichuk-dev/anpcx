"""Autotools projects: configured and built in a directory of anpcx."""
import shutil
import subprocess

import pytest

pytestmark = pytest.mark.skipif(not (shutil.which("make") and shutil.which("autoreconf")), reason="needs autotools and make")

CONFIGURE = "AC_INIT([app], [1])\nAM_INIT_AUTOMAKE([foreign])\nAC_PROG_CXX\nAC_CONFIG_FILES([Makefile])\nAC_OUTPUT\n"
MAKEFILE = "bin_PROGRAMS = app\napp_SOURCES = main.cpp\nTESTS = app\n"
MAIN = """#include <cstdio>
#ifndef GREETING
#define GREETING 1
#endif
int main() { std::printf("from autotools %d\\n", GREETING); return 0; }
"""


@pytest.fixture
def project(tmp_path):
    (tmp_path / "configure.ac").write_text(CONFIGURE)
    (tmp_path / "Makefile.am").write_text(MAKEFILE)
    (tmp_path / "main.cpp").write_text(MAIN)
    return tmp_path


def test_a_checkout_is_configured_once_and_built_outside_its_sources(ok, project):
    # Given a configure.ac without a configure script
    # When it is built, run, tested and built again
    ok("build", cwd=project)
    ran = ok("run", cwd=project)
    ok("test", cwd=project)
    again = ok("build", cwd=project)

    # Then autoreconf made the script, and only it wrote beside the sources
    assert "from autotools 1" in ran
    assert (project / "configure").exists()
    assert not (project / "Makefile").exists() and not (project / "main.o").exists()
    assert "checking for" not in again


def test_a_changed_definition_configures_and_compiles_again(ok, project):
    # Given a built project
    ok("build", cwd=project)

    # When the preprocessor flags change
    ran = ok("run", "-DCPPFLAGS=-DGREETING=2", cwd=project)

    # Then the program was compiled with them
    assert "from autotools 2" in ran


def test_a_failing_compile_fails_the_build(ok, project):
    # Given a source that does not compile
    (project / "main.cpp").write_text("int main( {\n")

    # When built
    output = ok("build", code=1, cwd=project)

    # Then anpcx says so
    assert "build failed" in output


def test_a_directory_configured_by_hand_is_only_built(ok, project):
    # Given a build directory with a Makefile anpcx did not make
    (project / "out").mkdir()
    (project / "out" / "Makefile").write_text("all:\n\t@echo hand made\n")

    # When anpcx builds there
    output = ok("build", "--build-dir", "out", cwd=project)

    # Then make ran it and nothing configured over it
    assert "hand made" in output
    assert not (project / "configure").exists()


def test_a_tree_configured_in_place_is_still_built_by_make(ok, project):
    # Given a tree the user configured beside its sources
    subprocess.run(["autoreconf", "-i"], cwd=project, check=True, capture_output=True)
    subprocess.run(["./configure"], cwd=project, check=True, capture_output=True)

    # When built and run
    ran = ok("run", cwd=project)

    # Then it is built where it was configured
    assert "from autotools 1" in ran
    assert (project / "app").exists()


def test_a_variable_the_project_declares_configures_again(ok, project):
    # Given a project with a precious variable of its own
    (project / "configure.ac").write_text(CONFIGURE.replace("AC_PROG_CXX\n", "AC_PROG_CXX\nAC_ARG_VAR([MYVAR], [mine])\n"))
    ok("build", cwd=project)

    # When it changes
    output = ok("build", cwd=project, MYVAR="changed")

    # Then configure ran again
    assert "checking for" in output
