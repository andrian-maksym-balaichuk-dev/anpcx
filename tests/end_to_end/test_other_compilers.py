"""Compilers that are a Clang or a GCC under another name: Emscripten for real where it is installed, the rest named by
scripts that answer for them."""
import os
import shutil
import stat

import pytest

SOURCE = '#include <cstdio>\nint main() { std::puts("ran"); }\n'


@pytest.mark.skipif(not (shutil.which("em++") and shutil.which("node")), reason="needs Emscripten and node")
def test_emscripten_builds_a_program_that_node_runs(ok, tmp_path):
    (tmp_path / "main.cpp").write_text(SOURCE)

    first = ok("run", "main.cpp", "--compiler", shutil.which("em++"), cwd=tmp_path)
    second = ok("run", "main.cpp", "--compiler", shutil.which("em++"), cwd=tmp_path)

    # Then it ran twice, the second time from the stored program and its .wasm
    assert "ran" in first and "ran" in second


@pytest.mark.skipif(os.name == "nt" or not shutil.which("clang++"), reason="the stand-in is a script around clang++")
@pytest.mark.parametrize("name, macro", [("icpx", "__INTEL_LLVM_COMPILER 20250000")])
def test_a_clang_with_another_name_is_identified_by_what_it_predefines(ok, tmp_path, name, macro):
    # Given a compiler that is clang++ and says it is icpx
    script = tmp_path / "bin" / name
    script.parent.mkdir()
    script.write_text(f"""#!/bin/sh
if [ "$1" = "-dM" ]; then
  {shutil.which("clang++")} "$@"
  echo '#define {macro}'
else
  echo "$@" >> '{tmp_path / "calls"}'
  exec {shutil.which("clang++")} "$@"
fi
""")
    script.chmod(script.stat().st_mode | stat.S_IEXEC)
    (tmp_path / "main.cpp").write_text(SOURCE)

    # When it builds a file
    assert "ran" in ok("run", "main.cpp", "--compiler", str(script), cwd=tmp_path)

    # Then it was driven as a GNU-style compiler
    assert "-std=c++" in (tmp_path / "calls").read_text()
