"""Xmake projects: configured and built in a directory of anpcx."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not shutil.which("xmake"), reason="needs xmake")

XMAKE = """add_rules("mode.debug", "mode.release")
option("greeting", {default = "1"})
target("app")
  set_kind("binary")
  add_files("main.cpp")
  add_options("greeting")
  on_load(function (target) target:add("defines", "GREETING=" .. get_config("greeting")) end)
  add_tests("default")
"""
MAIN = '#include <cstdio>\nint main() { std::printf("from xmake %d\\n", GREETING); return 0; }\n'


@pytest.fixture
def project(tmp_path):
    root = tmp_path / "my app"
    root.mkdir()
    (root / "xmake.lua").write_text(XMAKE)
    (root / "main.cpp").write_text(MAIN)
    return root


def test_an_xmake_project_builds_runs_and_tests_without_writing_beside_its_sources(ok, project):
    # Given an xmake.lua and a source
    # When it is built, run and tested
    ok("build", cwd=project)
    ran = ok("run", cwd=project)
    tested = ok("test", cwd=project)

    # Then xmake did the work, and everything it wrote is anpcx's
    assert "from xmake 1" in ran
    assert "passed" in tested
    assert not (project / ".xmake").exists() and not (project / "build").exists()


def test_a_definition_is_an_option_of_the_project_and_can_be_taken_back(ok, project):
    # Given a project with an option
    # When it is set, and then not
    first = ok("run", "-Dgreeting=2", cwd=project)
    second = ok("run", cwd=project)

    # Then the program follows
    assert "from xmake 2" in first
    assert "from xmake 1" in second


def test_a_project_without_tests_is_not_reported_as_passing(ok, project):
    # Given no add_tests
    (project / "xmake.lua").write_text(XMAKE.replace('  add_tests("default")\n', ""))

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


def test_a_second_build_leaves_the_program_alone(ok, project):
    # Given a built project
    ok("build", cwd=project)
    program = next((project / ".anpcx" / "build").rglob("release/app"))
    stamp = program.stat().st_mtime_ns

    # When nothing changed
    ok("build", cwd=project)

    # Then xmake linked nothing again
    assert program.stat().st_mtime_ns == stamp
