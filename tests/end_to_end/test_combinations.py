"""Target kinds, ownership, generators and pairs that do not exist, with the real tools."""
import shutil

import pytest

TARGETS = """[project]
name = "kinds"
[target.st]
type = "static"
sources = ["st.cpp"]
public-include = ["include"]
[target.sh]
type = "shared"
sources = ["sh.cpp"]
[target.obj]
type = "object"
sources = ["obj.cpp"]
[target.iface]
type = "interface"
aliases = ["kinds::iface"]
interface-defines = ["IFACE=40"]
[target.app]
sources = ["main.cpp"]
link = ["st", "sh", "obj", "kinds::iface"]
test = true
"""
MAIN = """#include <cstdio>
#include "st.h"
int sh();
int obj();
int main() { std::printf("%d\\n", IFACE + st() + sh() + obj()); }
"""


@pytest.fixture
def kinds(tmp_path):
    root = tmp_path / "kinds"
    (root / "include").mkdir(parents=True)
    (root / "anpcx.toml").write_text(TARGETS)
    (root / "include/st.h").write_text("int st();\n")
    (root / "st.cpp").write_text("int st() { return 1; }\n")
    (root / "sh.cpp").write_text(
        '#ifdef _WIN32\n__declspec(dllexport)\n#endif\nint sh() { return 1; }\n')
    (root / "obj.cpp").write_text("int obj() { return 0; }\n")
    (root / "main.cpp").write_text(MAIN)
    return root


@pytest.mark.parametrize("generator", ["Ninja", "Ninja Multi-Config", "Unix Makefiles"])
def test_every_kind_of_target_builds_runs_and_tests(ok, anpcx, kinds, generator):
    if not shutil.which("make" if "Make" in generator else "ninja"):
        pytest.skip(f"{generator} is not installed")
    choice = ("--generator", generator, "--target", "app")

    result = anpcx("run", *choice, cwd=kinds)

    assert result.stdout.strip().endswith("42"), result.stderr
    ok("test", "--generator", generator, cwd=kinds)
    (kinds / "st.cpp").write_text("int st() { return 2; }\n")
    assert anpcx("run", *choice, "--release", cwd=kinds).stdout.strip().endswith("43")


def test_the_projects_own_build_and_the_native_one_are_both_there(anpcx, ok, kinds):
    (kinds / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(own CXX)\nadd_executable(own own.cpp)\n")
    (kinds / "own.cpp").write_text('#include <cstdio>\nint main() { std::puts("own"); }\n')

    assert anpcx("run", "--mode", "native", "--target", "app", cwd=kinds).stdout.strip().endswith("42")
    assert anpcx("run", "--mode", "legacy", cwd=kinds).stdout.strip().endswith("own")


@pytest.mark.parametrize("arguments", [
    ["--system", "xmake"],
    ["--provider", "nonsense"],
    ["--generator", "Ninja", "--system", "meson"],
])
def test_a_pair_that_does_not_exist_fails_before_anything_is_written(anpcx, tmp_path, arguments):
    (tmp_path / "CMakeLists.txt").write_text("project(x)\n")
    (tmp_path / "meson.build").write_text("project('x', 'cpp')\n")
    (tmp_path / "xmake.lua").write_text("")
    (tmp_path / "vcpkg.json").write_text("{}")
    before = sorted(p.name for p in tmp_path.iterdir())

    result = anpcx("build", *arguments, cwd=tmp_path)

    assert result.returncode in (2, 3, 4), result.stderr
    assert sorted(p.name for p in tmp_path.iterdir() if p.name != "cache") == before


def test_a_vcpkg_manifest_with_meson_is_refused_before_anything_is_written(anpcx, tmp_path):
    (tmp_path / "meson.build").write_text("project('x', 'cpp')\n")
    (tmp_path / "vcpkg.json").write_text('{"dependencies": ["fmt"]}')
    before = sorted(p.name for p in tmp_path.iterdir())

    result = anpcx("build", cwd=tmp_path)

    assert result.returncode == 4, result.stderr
    assert sorted(p.name for p in tmp_path.iterdir() if p.name != "cache") == before
