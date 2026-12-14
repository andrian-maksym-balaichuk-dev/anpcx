"""vcpkg's packages without CMake: single files and Meson. Needs network: pytest -m network"""
import os
import pathlib
import shutil

import pytest

VCPKG = os.environ.get("VCPKG_ROOT", "")
pytestmark = [
    pytest.mark.network,
    pytest.mark.skipif(not pathlib.Path(VCPKG).is_dir() or not shutil.which("pkg-config"),
                       reason="needs vcpkg (through VCPKG_ROOT) and pkg-config"),
]
# A compiled library, one that depends on it, and one of headers only.
PROGRAM = """#include <spdlog/spdlog.h>
#include <stb_image.h>
int main() { fmt::print("fmt says {} {}\\n", 42, STBI_VERSION); }
"""


def test_a_single_file_links_vcpkg_libraries_and_reuses_them(ok, anpcx, tmp_path):
    (tmp_path / "one.cpp").write_text(PROGRAM)
    command = ("run", "one.cpp", "--provider", "vcpkg", "--with", "spdlog", "--with", "stb")

    assert "fmt says 42" in ok(*command)

    again = anpcx(*command, ANPCX_SPAWN_LOG=str(tmp_path / "spawned"))
    assert "fmt says 42" in again.stdout, again.stderr
    spawned = (tmp_path / "spawned").read_text()
    assert "vcpkg" not in spawned.replace(str(tmp_path), "") and "pkg-config" not in spawned, spawned


@pytest.mark.skipif(not shutil.which("meson"), reason="needs Meson")
def test_a_meson_project_takes_its_dependencies_from_vcpkg(ok, tmp_path):
    (tmp_path / "anpcx.toml").write_text(
        '[project]\nname = "app"\n[package]\nprovider = "vcpkg"\ndependencies = "anpcx"\n'
        '[dependencies]\nspdlog = "*"\nstb = "*"\n')
    (tmp_path / "meson.build").write_text(
        "project('app', 'cpp', default_options: ['cpp_std=c++20'])\n"
        "executable('app', 'main.cpp', dependencies: [dependency('spdlog'), dependency('stb')])\n")
    (tmp_path / "main.cpp").write_text(PROGRAM)

    assert "fmt says 42" in ok("run")
    commands = next(tmp_path.glob(".anpcx/build/*/compile_commands.json")).read_text()
    assert "deps/vcpkg" in commands, "another fmt on this machine was used"
    assert "0 steps" in ok("build")
    assert "synced" in ok("sync")


def test_a_port_with_several_modules_links_them_all_unless_one_is_named(anpcx, ok, tmp_path):
    (tmp_path / "anpcx.toml").write_text(
        '[project]\nname = "app"\n[package]\nprovider = "vcpkg"\ndependencies = "anpcx"\n'
        '[dependencies]\nlibpng = "*"\n')
    (tmp_path / "one.cpp").write_text(
        '#include <png.h>\n#include <cstdio>\nint main() { std::printf("png %u\\n", png_access_version_number()); }\n')
    single = ("run", "one.cpp", "--provider", "vcpkg", "--with", "libpng")

    assert "png 1" in ok(*single)

    source = (tmp_path / "one.cpp").read_text()
    header = ('// /// script\n// [dependencies]\n// libpng = "*"\n// [providers.vcpkg]\n'
              '// ports.libpng.modules = ["%s"]\n// ///\n')
    (tmp_path / "one.cpp").write_text(header % "libpng16" + source)
    assert "png 1" in ok("run", "one.cpp", "--provider", "vcpkg")

    (tmp_path / "one.cpp").write_text(header % "no-such-module" + source)
    wrong = anpcx("run", "one.cpp", "--provider", "vcpkg")
    assert wrong.returncode != 0 and "no-such-module" in wrong.stderr, wrong.stderr
