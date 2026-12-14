"""Generators and compilers, with the real tools."""
import os
import shutil
import subprocess
import sys

import pytest

SOURCE = '#include <cstdio>\nint main() { std::puts("built"); }\n'


@pytest.fixture
def app(tmp_path):
    (tmp_path / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nadd_executable(app main.cpp)\n")
    (tmp_path / "main.cpp").write_text(SOURCE)
    return tmp_path


def has_full_xcode():
    result = subprocess.run(["xcode-select", "-p"], capture_output=True, text=True)
    return result.returncode == 0 and "CommandLineTools" not in result.stdout


@pytest.mark.parametrize("generator, here", [
    ("Xcode", sys.platform == "darwin" and has_full_xcode()),
    ("Visual Studio 17 2022", sys.platform == "win32"),
    ("NMake Makefiles", sys.platform == "win32"),
    ("MinGW Makefiles", bool(shutil.which("mingw32-make"))),
])
def test_a_platforms_own_generator_builds_there_and_fails_elsewhere(ok, anpcx, app, generator, here):
    if here:
        assert "built" in ok("run", "--generator", generator)
        return

    result = anpcx("build", "--generator", generator)

    assert result.returncode != 0 and "error" in result.stderr, result.stderr
    assert not list(app.rglob("app.exe")) and not (app / "app").exists()


COMPILERS = [name for name in ("/usr/bin/clang++", "/opt/homebrew/opt/llvm/bin/clang++", "/opt/homebrew/bin/g++-15",
                               shutil.which("g++"), shutil.which("clang++")) if name and os.path.exists(name)]


@pytest.mark.parametrize("compiler", sorted(set(COMPILERS)))
def test_every_installed_compiler_builds_a_project_and_a_single_file(ok, app, compiler):
    assert "built" in ok("run", CXX=compiler, ANPCX_CACHE_DIR=str(app / "one"))
    assert "built" in ok("run", "main.cpp", CXX=compiler)


def test_a_toolchain_file_of_the_users_own_is_passed_on(ok, app):
    (app / "own.cmake").write_text('file(WRITE "${CMAKE_SOURCE_DIR}/used" "")\n')

    assert "built" in ok("run", "-DCMAKE_TOOLCHAIN_FILE=own.cmake")

    assert (app / "used").exists()
