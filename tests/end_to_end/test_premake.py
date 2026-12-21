"""Premake projects: premake writes the Makefiles, make builds them."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not (shutil.which("premake5") and shutil.which("make")), reason="needs premake5")

SCRIPT = """newoption { trigger = "greeting", description = "number" }
workspace "demo"
  location "out"
  configurations { "Debug", "Release" }
project "app"
  kind "ConsoleApp"
  language "C++"
  files { "main.cpp" }
  defines { "GREETING=" .. (_OPTIONS["greeting"] or "1") }
  filter "configurations:Release"
    defines { "NDEBUG" }
"""
MAIN = """#include <cstdio>
int main()
{
#ifdef NDEBUG
    std::printf("release %d\\n", GREETING);
#else
    std::printf("debug %d\\n", GREETING);
#endif
}
"""


@pytest.fixture
def project(tmp_path):
    root = tmp_path / "my app"
    root.mkdir()
    (root / "premake5.lua").write_text(SCRIPT)
    (root / "main.cpp").write_text(MAIN)
    return root


def test_a_premake_project_is_built_where_its_script_says(ok, project):
    # Given a script with a location of its own
    # When each configuration is run
    debug = ok("run", "--debug", "-Dgreeting=2", cwd=project)
    release = ok("run", "--release", cwd=project)

    # Then each got its own program
    assert "debug 2" in debug and "release 1" in release
    assert (project / "out" / "Makefile").exists()


def test_a_makefile_of_the_users_is_not_overwritten(ok, project):
    # Given a hand-written Makefile beside the script
    (project / "Makefile").write_text("all:\n")

    # When built
    refused = ok("build", "--system", "premake", code=2, cwd=project)

    # Then it stays
    assert "would be overwritten" in refused
    assert (project / "Makefile").read_text() == "all:\n"


def test_a_failing_compile_fails_the_build(ok, project):
    # Given a source that does not compile
    (project / "main.cpp").write_text("int main( {\n")

    # When built
    output = ok("build", code=1, cwd=project)

    # Then anpcx says so
    assert "build failed" in output
