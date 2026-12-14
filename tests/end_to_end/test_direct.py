"""Programs of several sources built without a build system."""
import shutil
import subprocess
import sys

import pytest

MAIN = '#include <stdio.h>\n#include "a.h"\nint main(void) { printf("sum %d\\n", a() + b()); return 0; }\n'
HEADER = '#ifdef __cplusplus\nextern "C" {\n#endif\nint a(void);\nint b(void);\n#ifdef __cplusplus\n}\n#endif\n'
SOURCES = ("main.c", "a.c", "b.cpp")


@pytest.fixture
def program(tmp_path):
    (tmp_path / "main.c").write_text(MAIN)
    (tmp_path / "a.h").write_text(HEADER)
    (tmp_path / "a.c").write_text('#include "a.h"\nint a(void) { int class = 40; return class; }\n')  # C, not C++
    (tmp_path / "b.cpp").write_text('#include "a.h"\nint b() { auto x = 2; return x; }\n')
    return tmp_path


def compiled(anpcx, tmp_path, *extra):
    """Runs the program and returns the sources a compiler was started for."""
    log = tmp_path / "spawned"
    log.unlink(missing_ok=True)
    result = anpcx("run", *SOURCES, *extra, ANPCX_SPAWN_LOG=str(log))
    assert result.returncode == 0, result.stderr
    assert "sum 42" in result.stdout, result.stdout
    return log.read_text()


@pytest.mark.skipif(sys.platform == "win32", reason="the spawn log names drivers differently")
def test_only_what_changed_is_compiled_again(anpcx, program):
    compiled(anpcx, program)

    assert compiled(anpcx, program).count("\n") == 1, "nothing but the program"

    (program / "b.cpp").write_text('#include "a.h"\nint b() { return 2; }\n')
    one = compiled(anpcx, program)
    (program / "a.h").write_text(HEADER + "// touched\n")
    all_three = compiled(anpcx, program)

    assert one.count("\n") < all_three.count("\n"), (one, all_three)


def test_a_missing_source_is_refused(anpcx, program):
    result = anpcx("run", "main.c", "none.c")

    assert result.returncode != 0 and "none.c" not in result.stdout and "no such file" in result.stderr, result.stderr


def test_a_failed_source_leaves_the_others_built(anpcx, program):
    (program / "b.cpp").write_text("int b( {\n")
    assert anpcx("run", *SOURCES).returncode != 0

    (program / "b.cpp").write_text('#include "a.h"\nint b() { return 2; }\n')

    assert "sum 42" in anpcx("run", *SOURCES).stdout


@pytest.mark.skipif(sys.platform != "darwin" or not shutil.which("lipo"), reason="needs the Mac SDK")
def test_a_target_triple_compiles_for_another_architecture(anpcx, program, environment):
    # A clang that is not Apple's finds the SDK for its own triple only; SDKROOT names it for another.
    sdk = subprocess.run(["xcrun", "--show-sdk-path"], capture_output=True, text=True).stdout.strip()
    result = anpcx("run", *SOURCES, "--target-triple", "x86_64-apple-macos13", SDKROOT=sdk)

    binary = next(path for path in program.rglob("app-*") if path.is_file() and path.suffix == "")
    assert result.returncode in (0, 126), result.stderr  # runs only under Rosetta
    assert subprocess.run(["lipo", "-archs", str(binary)], capture_output=True, text=True).stdout.strip() == "x86_64"


def test_a_target_triple_is_for_single_files(anpcx, program):
    result = anpcx("build", "--target-triple", "x86_64-linux-gnu")

    assert result.returncode == 2 and "--target-triple" in result.stderr, result.stderr
