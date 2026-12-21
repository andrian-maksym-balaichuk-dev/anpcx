"""GN projects: gn writes ninja files in a directory of anpcx."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not (shutil.which("gn") and shutil.which("ninja")), reason="needs gn and ninja")

BUILD = 'toolchain("host") {\n  tool("cxx") {\n    depfile = "{{output}}.d"\n    depsformat = "gcc"\n    command = "c++ -MMD -MF $depfile {{defines}} -c {{source}} -o {{output}}"\n    outputs = [ "{{source_out_dir}}/{{source_name_part}}.o" ]\n  }\n  tool("link") {\n    command = "c++ {{inputs}} -o {{output}}"\n    outputs = [ "{{root_out_dir}}/{{target_output_name}}" ]\n  }\n  tool("stamp") {\n    command = "touch {{output}}"\n  }\n}\ndeclare_args() {\n  greeting = 1\n}\nexecutable("app") {\n  sources = [ "main.cpp" ]\n  defines = [ "GREETING=$greeting" ]\n}\n'
MAIN = """#include <cstdio>
#ifndef GREETING
#define GREETING 1
#endif
int main() { std::printf("from gn %d\\n", GREETING); return 0; }
"""


@pytest.fixture
def project(tmp_path):
    (tmp_path / ".gn").write_text('buildconfig = "//BUILDCONFIG.gn"\n')
    (tmp_path / "BUILDCONFIG.gn").write_text('set_default_toolchain("//:host")\n')
    (tmp_path / "BUILD.gn").write_text(BUILD)
    (tmp_path / "main.cpp").write_text(MAIN)
    return tmp_path


def test_a_gn_project_builds_and_runs_outside_its_sources(ok, project):
    # When run
    ran = ok("run", cwd=project)

    # Then gn and ninja did the work, away from the sources
    assert "from gn 1" in ran
    assert not (project / "out").exists() and not (project / "build.ninja").exists()


def test_a_definition_is_a_gn_argument_and_can_be_taken_back(ok, project):
    # When an argument of the project is set, and then not
    first = ok("run", "-Dgreeting=2", cwd=project)
    second = ok("run", cwd=project)

    # Then the program follows
    assert "from gn 2" in first
    assert "from gn 1" in second


def test_a_failing_compile_fails_the_build(ok, project):
    (project / "main.cpp").write_text("int main( {\n")

    assert "build failed" in ok("build", code=1, cwd=project)
