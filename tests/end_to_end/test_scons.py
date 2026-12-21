"""SCons projects: built by scons where the SConstruct says."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not shutil.which("scons"), reason="needs scons")

SCRIPT = """env = Environment(CPPDEFINES=['GREETING=' + ARGUMENTS.get('greeting', '1')])
app = env.Program('app', 'main.cpp')
Default(app)
env.AlwaysBuild(env.Alias('test', app, './app'))
"""
MAIN = '#include <cstdio>\nint main() { std::printf("from scons %d\\n", GREETING); return 0; }\n'


@pytest.fixture
def project(tmp_path):
    (tmp_path / "SConstruct").write_text(SCRIPT)
    (tmp_path / "main.cpp").write_text(MAIN)
    return tmp_path


def test_an_scons_project_builds_runs_and_tests(ok, project):
    # Given an SConstruct and a source
    # When it is built with an argument, run and tested
    ran = ok("run", "-Dgreeting=2", cwd=project)
    tested = ok("test", "-Dgreeting=2", cwd=project)

    # Then scons did the work with it
    assert "from scons 2" in ran and "from scons 2" in tested


def test_a_second_build_leaves_the_program_alone(ok, project):
    # Given a built project
    ok("build", cwd=project)
    stamp = (project / "app").stat().st_mtime_ns

    # When nothing changed
    ok("build", cwd=project)

    # Then scons rebuilt nothing
    assert (project / "app").stat().st_mtime_ns == stamp


def test_a_provider_that_cannot_reach_an_sconstruct_is_refused(ok, project):
    # Given a conanfile beside the SConstruct
    (project / "conanfile.txt").write_text("[requires]\nfmt/11.0.2\n")

    # When built
    refused = ok("build", code=4, cwd=project)

    # Then anpcx says how to go on
    assert "--provider none" in refused
