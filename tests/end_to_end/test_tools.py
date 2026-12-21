"""`anpcx <tool>`: the real programs, on a project anpcx built."""
import shutil
import subprocess

import pytest

LISTS = """cmake_minimum_required(VERSION 3.20)
project(demo CXX)
add_executable(app main.cpp)
target_compile_definitions(app PRIVATE NEEDED=1)
"""
# Compiles only with the definition that the database carries.
MAIN = """#ifndef NEEDED
#error no database
#endif
int main() { return 0; }
"""


def need(program):
    if not shutil.which(program):
        pytest.skip(f"needs {program}")


@pytest.fixture
def built(ok, tmp_path):
    need("cmake")
    (tmp_path / "CMakeLists.txt").write_text(LISTS)
    (tmp_path / "main.cpp").write_text(MAIN)
    ok("build", cwd=tmp_path)
    return tmp_path


def test_clang_tidy_reads_the_database_of_the_build(ok, built):
    need("clang-tidy")
    # When a file is checked without naming the build
    output = ok("clang-tidy", "--checks=-*,bugprone-*", "main.cpp", cwd=built)

    # Then it was compiled as the build compiles it
    assert "no database" not in output


def test_cppcheck_checks_the_files_of_the_database(ok, built):
    need("cppcheck")
    # When run without files
    output = ok("cppcheck", cwd=built)

    # Then it checked what the build compiles
    assert "main.cpp" in output


def test_clangd_checks_a_file_with_the_database(ok, built):
    need("clangd")
    # When asked to check one file
    output = ok("clangd", "--check=main.cpp", cwd=built)

    # Then it found the compile command
    assert "no database" not in output


def test_clang_format_formats(ok, tmp_path):
    need("clang-format")
    (tmp_path / "a.cpp").write_text("int  main(){return 0;}\n")

    assert "int main()" in ok("clang-format", "a.cpp", cwd=tmp_path)


def test_doxygen_writes_documentation(ok, tmp_path):
    need("doxygen")
    (tmp_path / "Doxyfile").write_text("GENERATE_LATEX=NO\n")

    ok("doxygen", cwd=tmp_path)

    assert (tmp_path / "html").is_dir()


@pytest.mark.parametrize("debugger, arguments", [
    ("lldb", ["--batch", "-o", "target create app", "-o", "image list app"]),
    ("gdb", ["--batch", "-ex", "file app", "-ex", "info files"]),
])
def test_a_debugger_loads_the_built_program(ok, tmp_path, debugger, arguments):
    need(debugger)
    (tmp_path / "main.cpp").write_text("int main() { return 0; }\n")
    compiler = shutil.which("c++") or pytest.skip("needs a compiler")
    subprocess.run([compiler, "-g", "-o", "app", "main.cpp"], cwd=tmp_path, check=True)

    assert "app" in ok(debugger, *arguments, cwd=tmp_path)
