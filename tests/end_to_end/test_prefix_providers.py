"""Spack, Nix and pixi stood in for by scripts: what anpcx asks of them, and building against what they name.

The real ones are covered by test_matrix.py where they are installed.
"""
import json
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
    root = tmp_path / "store/abcd-standin-1.0"
    (root / "include").mkdir(parents=True)
    (root / "lib/pkgconfig").mkdir(parents=True)
    (root / "include/standin.h").write_text("inline int standin() { return 7; }\n")
    (root / "lib/pkgconfig/standin.pc").write_text(
        f"Name: standin\nDescription: stand-in\nVersion: 1\nCflags: -I{root}/include -DSTANDIN=7\n")
    return root


@pytest.fixture
def tools(tmp_path, prefix):
    directory = tmp_path / "bin"
    state = tmp_path / "spack-installed"
    nodes = ('{"spec": {"nodes": [{"name": "standin", "version": "1.0", "hash": "abc123", '
             '"dependencies": [{"name": "dep", "hash": "def456"}]}, {"name": "dep", "version": "2", "hash": "def456"}]}}')
    stand_in(directory, "spack", f"""state = pathlib.Path({str(state)!r})
if sys.argv[1] == 'location':
    print({str(prefix)!r})
elif sys.argv[1] == 'install':
    state.touch()
elif sys.argv[1] == 'find':
    if not state.exists():
        sys.exit(1)
    print('[{{"name": "standin", "version": "1.0", "hash": "abc123"}}]')
elif sys.argv[1] == 'spec':
    print({nodes!r})
""")
    dependency = prefix.parent / "efgh-dep-2.1"
    dependency.mkdir()
    info = ('{"%s": {"references": ["%s"]}, "%s": {"references": []}}' % (prefix, dependency, dependency))
    stand_in(directory, "nix", f"""if 'build' in sys.argv:
    print({str(prefix)!r})
elif 'metadata' in sys.argv:
    print('{{"url": "github:stand/in/abc123"}}')
elif 'eval' in sys.argv:
    print('1.0', end='')
elif 'path-info' in sys.argv:
    print({info!r})
""")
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


@pytest.fixture
def declared(tmp_path):
    project = tmp_path / "project"
    (project / "src").mkdir(parents=True)
    (project / "src/main.cpp").write_text(MAIN)
    return project


def write_manifest(project, provider):
    (project / "anpcx.toml").write_text(
        f'[project]\nname = "app"\n[package]\nprovider = "{provider}"\n[dependencies]\nstandin = "*"\n')


def test_spack_pins_the_build_it_locked(ok, declared, tools, path):
    # Given a project that has been locked
    write_manifest(declared, "spack")
    ok("lock", cwd=declared, PATH=path)
    lock = json.loads((declared / "anpcx.lock").read_text())

    # Then the lock names the build
    assert lock["provider"] == "spack"
    assert lock["packages"] == [{"name": "standin", "version": "1.0", "detail": "abc123"}]

    # When it is built from the lock
    ok("build", "--locked", cwd=declared, PATH=path)

    # Then that build, and not a newer one, was installed
    assert "install standin/abc123" in (tools / "spack.log").read_text()


def test_spack_draws_the_tree(ok, declared, path):
    write_manifest(declared, "spack")

    output = ok("tree", cwd=declared, PATH=path)

    assert "standin" in output and "dep" in output


def test_spack_offline_uses_only_what_is_installed(ok, declared, tools, path):
    # Given a package that is not installed
    write_manifest(declared, "spack")

    # When asked to install offline
    output = ok("sync", "--offline", cwd=declared, PATH=path, code=2)

    # Then nothing was installed
    assert "--offline does not install it" in output
    assert "install" not in (tools / "spack.log").read_text().split()

    # And once it is installed, offline is enough
    ok("sync", cwd=declared, PATH=path)
    ok("sync", "--offline", cwd=declared, PATH=path)


def test_nix_pins_the_flake_it_locked(ok, declared, tools, path):
    # Given a project that has been locked
    write_manifest(declared, "nix")
    ok("lock", cwd=declared, PATH=path)
    lock = json.loads((declared / "anpcx.lock").read_text())
    assert lock["provider"] == "nix"
    assert {"name": "(flake)", "version": "github:stand/in/abc123", "detail": ""} in lock["packages"]

    # When it is built from the lock
    ok("build", "--locked", cwd=declared, PATH=path)

    # Then the revision, not the registry's nixpkgs, was built
    assert "github:stand/in/abc123#standin^*" in (tools / "nix.log").read_text()


def test_nix_draws_the_tree_and_stays_offline(ok, declared, tools, path):
    write_manifest(declared, "nix")

    output = ok("tree", "--offline", cwd=declared, PATH=path)

    assert "standin" in output and "dep" in output
    assert all("--offline" in line for line in (tools / "nix.log").read_text().splitlines())


def test_locked_needs_a_lockfile(ok, declared, path):
    write_manifest(declared, "nix")

    output = ok("build", "--locked", cwd=declared, PATH=path, code=2)

    assert "needs" in output and "anpcx lock" in output
