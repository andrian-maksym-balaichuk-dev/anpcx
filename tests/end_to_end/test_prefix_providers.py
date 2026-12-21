"""Spack, Nix and pixi stood in for by scripts: what anpcx asks of them, and building against what they name.

The real ones are covered by test_matrix.py where they are installed.
"""
import os
import shutil
import sys

import pytest

pytestmark = pytest.mark.skipif(os.name == "nt" or not (shutil.which("cmake") and shutil.which("pkg-config")),
                                reason="needs cmake, pkg-config and scripts that run as programs")

MAIN = '#include <standin.h>\nint main() { return STANDIN == standin() ? 0 : 1; }\n'


def stand_in(directory, name, body):
    directory.mkdir(exist_ok=True)
    script = directory / name
    script.write_text(f"#!{sys.executable}\nimport pathlib, sys\n"
                      f"with open({str(directory / (name + '.log'))!r}, 'a') as log:\n    log.write(' '.join(sys.argv[1:]) + '\\n')\n{body}")
    script.chmod(0o755)


@pytest.fixture
def prefix(tmp_path):
    """A package as they install one: a header and the pkg-config module that names it."""
    root = tmp_path / "store/standin"
    (root / "include").mkdir(parents=True)
    (root / "lib/pkgconfig").mkdir(parents=True)
    (root / "include/standin.h").write_text("inline int standin() { return 7; }\n")
    (root / "lib/pkgconfig/standin.pc").write_text(
        f"Name: standin\nDescription: stand-in\nVersion: 1\nCflags: -I{root}/include -DSTANDIN=7\n")
    return root


@pytest.fixture
def tools(tmp_path, prefix):
    directory = tmp_path / "bin"
    stand_in(directory, "spack", f"if sys.argv[1] == 'location':\n    print({str(prefix)!r})\n")
    stand_in(directory, "nix", f"print({str(prefix)!r})\n")
    return directory


@pytest.fixture
def path(tools):
    return str(tools) + os.pathsep + os.environ["PATH"]


@pytest.mark.parametrize("provider, asked", [("spack", "install standin"), ("nix", "nixpkgs#standin^*")])
def test_a_project_builds_against_what_was_installed(ok, tmp_path, tools, path, provider, asked):
    # Given an anpcx.toml project that depends on a package
    project = tmp_path / "project"
    (project / "src").mkdir(parents=True)
    (project / "src/main.cpp").write_text(MAIN)
    (project / "anpcx.toml").write_text(
        f'[project]\nname = "app"\n[package]\nprovider = "{provider}"\n[dependencies]\nstandin = "*"\n')

    # When it runs
    ok("run", cwd=project, PATH=path)

    # Then the package manager was asked for it
    assert asked in (tools / f"{provider}.log").read_text()


@pytest.mark.parametrize("provider", ["spack", "nix"])
def test_a_single_file_gets_the_flags(ok, tmp_path, path, provider):
    (tmp_path / "main.cpp").write_text("// /// script\n// [dependencies]\n// standin = \"*\"\n// ///\n" + MAIN)

    ok("run", "main.cpp", "--provider", provider, PATH=path)


def test_pixi_is_told_to_stay_offline(anpcx, tmp_path, tools, path):
    # Given a pixi project
    stand_in(tools, "pixi", "print('[]')\n")
    project = tmp_path / "project"
    project.mkdir()
    (project / "pixi.toml").write_text('[workspace]\nname = "app"\n')
    (project / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(app NONE)\n")

    # When the build may not use the network
    anpcx("build", "--offline", cwd=project, PATH=path)

    # Then pixi is told so
    assert "install --manifest-path" in (tools / "pixi.log").read_text()
    assert "--offline" in (tools / "pixi.log").read_text()
