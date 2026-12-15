"""Projects with a hand-written build.ninja: built by Ninja in their own directory."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not shutil.which("ninja"), reason="needs ninja")

NINJA = """rule cxx
  command = $${CXX:-c++} $$CPPFLAGS -o $out $in $$LDLIBS
rule run
  command = ./app > $out
build app: cxx main.cpp
build check: run app
default app
"""
MAIN = '#include <cstdio>\nint main() { std::puts("from ninja"); return 0; }\n'


@pytest.fixture
def project(tmp_path):
    (tmp_path / "build.ninja").write_text(NINJA.replace("build show: phony\n  command = true\n", ""))
    (tmp_path / "main.cpp").write_text(MAIN)
    return tmp_path


def test_a_ninja_file_project_builds_and_runs(ok, project):
    # Given a build.ninja and a source
    # When it is built and run
    ok("build", cwd=project)
    ran = ok("run", cwd=project)

    # Then ninja built the program in place
    assert (project / "app").exists()
    assert "from ninja" in ran


def test_the_check_target_is_the_test(ok, project):
    # Given a check target
    # When tested
    ok("test", cwd=project)

    # Then ninja ran it
    assert (project / "check").read_text() == "from ninja\n"


def test_a_second_build_leaves_the_work_to_ninja(ok, project):
    # Given a built project
    ok("build", cwd=project)
    stamp = (project / "app").stat().st_mtime_ns

    # When nothing changed
    ok("build", cwd=project)

    # Then ninja rebuilt nothing
    assert (project / "app").stat().st_mtime_ns == stamp


def test_a_failing_compile_fails_the_build(ok, project):
    # Given a source that does not compile
    (project / "main.cpp").write_text("int main( {\n")

    # When built
    output = ok("build", code=1, cwd=project)

    # Then anpcx says so
    assert "build failed" in output


def test_options_ninja_cannot_take_are_refused(ok, project):
    # Given a build.ninja project
    # When asked for a definition
    refused = ok("build", "-DA=1", code=2, cwd=project)

    # Then it says so instead of ignoring it
    assert "built in its own directory" in refused
