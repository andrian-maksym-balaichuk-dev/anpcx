"""anpcx.toml projects built by Meson, install, and cross files, with the real tools."""
import os
import platform
import shutil
import subprocess
import sys

import pytest

pytestmark = pytest.mark.skipif(not (shutil.which("meson") and shutil.which("ninja")), reason="needs Meson and Ninja")

PROJECT = """[project]
name = "kinds"
[target.app]
sources = ["src"]
link = ["st", "sh", "obj", "kinds::iface"]
test = true
[target.st]
type = "static"
sources = ["lib/st.cpp"]
public-include = ["include"]
[target.sh]
type = "shared"
sources = ["lib/sh.cpp"]
[target.obj]
type = "object"
sources = ["lib/obj.cpp"]
[target.iface]
type = "interface"
aliases = ["kinds::iface"]
interface-defines = ["IFACE=40"]
"""


@pytest.fixture
def kinds(tmp_path):
    for name in ("src", "lib", "include"):
        (tmp_path / name).mkdir()
    (tmp_path / "anpcx.toml").write_text(PROJECT)
    (tmp_path / "include/st.h").write_text("int st();\n")
    (tmp_path / "lib/st.cpp").write_text("int st() { return 1; }\n")
    (tmp_path / "lib/sh.cpp").write_text(
        "#ifdef _WIN32\n__declspec(dllexport)\n#endif\nint sh() { return 1; }\n")
    (tmp_path / "lib/obj.cpp").write_text("int obj() { return 0; }\n")
    (tmp_path / "src/main.cpp").write_text(
        '#include <cstdio>\n#include "st.h"\nint sh(); int obj();\n'
        'int main() { std::printf("sum %d\\n", IFACE + st() + sh() + obj()); }\n')
    return tmp_path


@pytest.mark.parametrize("system", ["meson", "cmake"])
def test_native_targets_run_test_and_install_below_the_prefix(ok, kinds, system):
    assert "sum 42" in ok("run", "--system", system, "--target", "app")
    ok("test", "--system", system)

    ok("install", "--system", system, "--prefix", "out")

    assert list((kinds / "out/bin").glob("app*"))
    assert list((kinds / "out").rglob("*st.*"))
    assert not (kinds / "meson.build").exists() and not (kinds / "CMakeLists.txt").exists()


def test_a_new_source_file_reaches_the_generated_build(ok, kinds):
    ok("build", "--system", "meson")
    assert "0 steps" in ok("build", "--system", "meson")

    (kinds / "src/extra.cpp").write_text("int extra() { return 0; }\n")

    assert "0 steps" not in ok("build", "--system", "meson")


@pytest.mark.parametrize("text, message", [
    ('[target.a]\nsources = ["a.cpp"]\nlink = ["nothing"]\n', "neither a target nor a dependency"),
    ('[target.a]\ntype = "static"\nsources = ["a.cpp"]\nlink = ["b"]\n'
     '[target.b]\ntype = "static"\nsources = ["a.cpp"]\nlink = ["a"]\n', "links itself"),
])
def test_links_meson_cannot_express_are_refused(anpcx, tmp_path, text, message):
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "x"\n' + text)
    (tmp_path / "a.cpp").write_text("int a;\n")

    result = anpcx("build", "--system", "meson")

    assert result.returncode != 0 and message in result.stderr, result.stderr


def test_install_needs_a_prefix(anpcx, kinds):
    result = anpcx("install")

    assert result.returncode == 2 and "--prefix" in result.stderr, result.stderr


@pytest.mark.skipif(sys.platform != "darwin" or platform.machine() != "arm64", reason="cross build of the Mac SDK")
def test_a_cross_file_builds_for_the_other_architecture(ok, kinds, tmp_path):
    (tmp_path / "x86_64.ini").write_text(
        "[binaries]\nc = ['clang', '-arch', 'x86_64']\ncpp = ['clang++', '-arch', 'x86_64']\n"
        "[host_machine]\nsystem = 'darwin'\ncpu_family = 'x86_64'\ncpu = 'x86_64'\nendian = 'little'\n")
    with (kinds / "anpcx.toml").open("a") as manifest:
        manifest.write(f'[systems.meson]\nargs = ["--cross-file", "{(tmp_path / "x86_64.ini").as_posix()}"]\n')

    ok("build", "--system", "meson")

    binary = next(p for p in kinds.glob(".anpcx/build/meson-*/app") if p.is_file())
    assert subprocess.run(["lipo", "-archs", str(binary)], capture_output=True, text=True).stdout.strip() == "x86_64"
