"""lock, tree, --locked and --offline with the real conda, pixi and xrepo. Needs network: pytest -m network"""
import shutil

import pytest

pytestmark = pytest.mark.network

PROGRAMS = {"conda": ("micromamba", "mamba", "conda"), "pixi": ("pixi",), "xrepo": ("xrepo",)}


@pytest.fixture(params=sorted(PROGRAMS))
def project(request, tmp_path):
    if not any(map(shutil.which, PROGRAMS[request.param])):
        pytest.skip(f"{request.param} is not installed")
    (tmp_path / "anpcx.toml").write_text(
        f'[project]\nname = "app"\n[package]\nprovider = "{request.param}"\ndependencies = "anpcx"\n[dependencies]\nzlib = "*"\n')
    # xrepo links only what Make-like systems and direct builds take flags for.
    (tmp_path / "Makefile").write_text("app:\n\ttrue\n")
    return request.param, tmp_path


def test_a_lock_is_made_drawn_and_honoured(ok, project):
    provider, root = project

    # When the project is locked
    ok("lock", cwd=root)

    # Then the lockfile names the package
    assert "zlib" in (root / "anpcx.lock").read_text()

    # And the tree shows it
    assert "zlib" in ok("tree", cwd=root)

    # And what the lock names installs, offline too
    ok("sync", "--locked", cwd=root)
    ok("sync", "--offline", cwd=root)


def test_locked_without_a_lockfile_fails(ok, project):
    _, root = project

    output = ok("sync", "--locked", cwd=root, code=2)

    assert "anpcx lock" in output


def test_a_pixi_project_of_its_own_is_locked_where_pixi_keeps_it(ok, tmp_path):
    if not shutil.which("pixi"):
        pytest.skip("pixi is not installed")
    (tmp_path / "pixi.toml").write_text('[workspace]\nname = "app"\nchannels = ["conda-forge"]\n'
                                        'platforms = ["osx-arm64", "linux-64", "linux-aarch64", "osx-64"]\n[dependencies]\nzlib = "*"\n')
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(app NONE)\n")

    ok("lock", cwd=tmp_path)

    assert "zlib" in (tmp_path / "pixi.lock").read_text()
    assert "zlib" in ok("tree", cwd=tmp_path)
    ok("sync", "--locked", cwd=tmp_path)
