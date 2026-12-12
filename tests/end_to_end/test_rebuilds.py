"""Skip rules: every kind of change must reach the build."""
import json
import os
import shutil

import pytest

LISTS = """cmake_minimum_required(VERSION 3.20)
project(inv CXX)
include(cmake/extra.cmake)
add_custom_command(OUTPUT gen.cpp COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_SOURCE_DIR}/gen.in gen.cpp DEPENDS gen.in)
add_executable(inv main.cpp gen.cpp)
target_compile_definitions(inv PRIVATE A=${A} P=${P} T=${TC})
"""
MAIN = """#include <cstdio>
int gen();
int main() { std::printf("%d %d %d %d\\n", A, P, T, gen()); }
"""


@pytest.fixture
def project(tmp_path):
    root = tmp_path / "inv"
    (root / "cmake").mkdir(parents=True)
    (root / "CMakeLists.txt").write_text(LISTS)
    (root / "cmake/extra.cmake").write_text("set(A 1)\n")
    (root / "gen.in").write_text("int gen() { return 1; }\n")
    (root / "main.cpp").write_text(MAIN)
    (tmp_path / "tc.cmake").write_text("set(TC 1)\n")
    preset(root, 1, tmp_path)
    return root


def preset(project, value, tmp_path):
    cache = {"P": str(value), "CMAKE_TOOLCHAIN_FILE": (tmp_path / "tc.cmake").as_posix()}
    configure = {"name": "p", "cacheVariables": cache}
    # Make compares whole seconds; Ninja does not.
    if shutil.which("ninja"):
        configure["generator"] = "Ninja"
    elif os.name != "nt":
        configure["generator"] = "Unix Makefiles"
    (project / "CMakePresets.json").write_text(json.dumps({"version": 3, "configurePresets": [configure]}))


def test_every_change_reaches_the_build(anpcx, project, tmp_path):
    def prints():
        result = anpcx("run", "--preset", "p", cwd=project)
        assert result.returncode == 0, result.stderr
        return result.stdout.strip()

    assert prints() == "1 1 1 1"
    (project / "cmake/extra.cmake").write_text("set(A 2)\n")
    assert prints() == "2 1 1 1", "included file change"
    preset(project, 2, tmp_path)
    assert prints() == "2 2 1 1", "preset change"
    (tmp_path / "tc.cmake").write_text("set(TC 2)\n")
    assert prints() == "2 2 2 1", "toolchain file change"
    (project / "gen.in").write_text("int gen() { return 2; }\n")
    assert prints() == "2 2 2 2", "generated source change"
    for artifact in (project / ".anpcx/build/preset-p").glob("inv*"):
        if artifact.is_file():
            artifact.unlink()
    assert prints() == "2 2 2 2", "removed artifact"


@pytest.mark.skipif(os.name == "nt", reason="the stand-in compiler is a POSIX shell script")
def test_a_changed_compiler_reconfigures(ok, project, tmp_path):
    compiler = tmp_path / "cxx"
    compiler.write_text('#!/bin/sh\nexec c++ "$@"\n')
    compiler.chmod(0o755)
    ok("build", "--preset", "p", cwd=project, CXX=str(compiler))

    compiler.write_text('#!/bin/sh\nexec c++ -DUNUSED_CHANGED "$@"\n')

    assert "(configure " in ok("build", "--preset", "p", cwd=project, CXX=str(compiler))
