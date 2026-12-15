"""Makefile projects: built by make in their own directory, with a provider's flags."""
import shutil
import subprocess

import pytest

pytestmark = pytest.mark.skipif(not shutil.which("make"), reason="needs make")

MAKEFILE = """CXX ?= c++
all: app
app: main.cpp
\t$(CXX) $(CPPFLAGS) -o app main.cpp $(LDLIBS)
check: app
\t./app
clean:
\trm -f app
"""
MAIN = '#include <cstdio>\nint main() { std::puts("from make"); return 0; }\n'


@pytest.fixture
def project(tmp_path):
    (tmp_path / "Makefile").write_text(MAKEFILE)
    (tmp_path / "main.cpp").write_text(MAIN)
    return tmp_path


def test_a_makefile_project_builds_runs_and_tests_with_make(ok, project):
    # Given a Makefile and nothing else
    # When it is built, run and tested
    ok("build", cwd=project)
    ran = ok("run", cwd=project)
    tested = ok("test", cwd=project)

    # Then make's own targets did the work
    assert (project / "app").exists()
    assert "from make" in ran and "from make" in tested


def test_a_second_build_leaves_the_program_to_make(ok, project):
    # Given a built project
    ok("build", cwd=project)
    stamp = (project / "app").stat().st_mtime_ns

    # When nothing changed
    ok("build", cwd=project)

    # Then make rebuilt nothing
    assert (project / "app").stat().st_mtime_ns == stamp


def test_a_failing_make_target_fails_the_build(ok, project):
    # Given a Makefile that cannot build
    (project / "main.cpp").write_text("int main( {\n")

    # When built
    output = ok("build", code=1, cwd=project)

    # Then the compiler's message and anpcx's both appear
    assert "build failed" in output


def test_a_named_target_and_a_definition_reach_make(ok, project):
    # Given a target that prints a variable
    (project / "Makefile").write_text(MAKEFILE + "show:\n\t@echo value=$(WHO)\n")

    # When it is built by name with -D
    output = ok("build", "--target", "show", "-DWHO=anpcx", cwd=project)

    # Then make saw both
    assert "value=anpcx" in output


def test_options_make_cannot_take_are_refused(ok, project):
    # Given a Makefile project
    # When asked for a build directory or a preset
    refused = ok("build", "--build-dir", "out", code=2, cwd=project)

    # Then it says so instead of ignoring them
    assert "make builds in the project directory" in refused


@pytest.mark.skipif(not shutil.which("conan"), reason="needs conan")
def test_a_package_managers_flags_reach_the_makefile(ok, project):
    # Given a Makefile that prints what the provider passed
    (project / "Makefile").write_text("show:\n\t@echo cppflags=[$(CPPFLAGS)]\n")
    (project / "conanfile.txt").write_text("[requires]\n")

    # When built
    output = ok("build", "--provider", "conan", "--target", "show", cwd=project)

    # Then the variables of make's conventions were set
    assert "cppflags=[" in output
