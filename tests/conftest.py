"""Shared by the black-box tests. ANPCX_BIN names the executable; the debug build is the default."""
import os
import pathlib
import shutil
import subprocess
import tempfile

import pytest

ROOT = pathlib.Path(__file__).resolve().parents[1]
# What a developer's shell may set that would change how projects build.
INHERITED = ("CMAKE_GENERATOR", "CMAKE_C_COMPILER_LAUNCHER", "CMAKE_CXX_COMPILER_LAUNCHER",
             "CMAKE_BUILD_PARALLEL_LEVEL", "CFLAGS", "CXXFLAGS", "CPPFLAGS", "LDFLAGS", "CONAN_HOME")


@pytest.fixture(scope="session")
def executable():
    path = pathlib.Path(os.environ.get("ANPCX_BIN", ROOT / "out/debug/bin/anpcx"))
    found = shutil.which(str(path.resolve()))  # adds .exe where the system needs it
    if not found:
        pytest.fail(f"no anpcx executable at {path}; build it or set ANPCX_BIN")
    return found


@pytest.fixture
def environment(tmp_path):
    values = {name: value for name, value in os.environ.items() if name not in INHERITED}
    # HOME stays: a per-user Conan install is found through it. Each tool's cache is redirected instead.
    return values | {"ANPCX_CACHE_DIR": str(tmp_path / "cache"), "CCACHE_DIR": str(tmp_path / "ccache")}


@pytest.fixture
def anpcx(executable, environment, tmp_path):
    def run(*arguments, cwd=tmp_path, **extra):
        # Files, not pipes: a helper a build leaves running would hold a pipe open and hang the test.
        # The limit is below CTest's, so that pytest names the test that hung.
        with tempfile.TemporaryFile("w+") as out, tempfile.TemporaryFile("w+") as err:
            result = subprocess.run([executable, *arguments], cwd=cwd, env=environment | extra, stdout=out,
                                    stderr=err, timeout=300)
            out.seek(0)
            err.seek(0)
            return subprocess.CompletedProcess(result.args, result.returncode, out.read(), err.read())
    return run


@pytest.fixture
def ok(anpcx):
    """Runs anpcx, expects an exit code (0 by default) and returns everything it printed."""
    def run(*arguments, code=0, **options):
        result = anpcx(*arguments, **options)
        output = result.stdout + result.stderr
        assert result.returncode == code, f"anpcx {' '.join(arguments)} exited {result.returncode}\n{output}"
        return output
    return run


ROOT_LISTS = """cmake_minimum_required(VERSION 3.20)
project(demo C CXX)
add_subdirectory(lib)
add_library(hdr INTERFACE)
target_include_directories(hdr INTERFACE include)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE st sh hdr)
if(WIN32)
    # Windows looks for a DLL beside the program.
    set_target_properties(sh PROPERTIES WINDOWS_EXPORT_ALL_SYMBOLS ON RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})
endif()
enable_testing()
add_test(NAME app COMMAND app)
"""
MAIN = """#include <cstdio>
#include "h.hpp"
extern "C" int st(void);
int sh();
int main() { std::printf("sum=%d\\n", st() + sh() + hdr()); }
"""


def git(project, *arguments):
    command = ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *arguments]
    return subprocess.run(command, cwd=project, check=True, capture_output=True, text=True).stdout


@pytest.fixture
def project(tmp_path):
    """Nested, with static, shared and header-only libraries and a test. The space is deliberate."""
    root = tmp_path / "my repo"
    (root / "lib").mkdir(parents=True)
    (root / "include").mkdir()
    (root / "CMakeLists.txt").write_text(ROOT_LISTS)
    (root / "lib/CMakeLists.txt").write_text("add_library(st STATIC st.c)\nadd_library(sh SHARED sh.cpp)\n")
    (root / "lib/st.c").write_text("int st(void) { return 1; }\n")
    (root / "lib/sh.cpp").write_text("int sh() { return 2; }\n")
    (root / "include/h.hpp").write_text("inline int hdr() { return 3; }\n")
    (root / "main.cpp").write_text(MAIN)
    git(root, "init", "-q")
    git(root, "add", ".")
    git(root, "commit", "-qm", "initial")
    return root
