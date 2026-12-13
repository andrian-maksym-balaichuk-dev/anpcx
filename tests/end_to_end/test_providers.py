"""The same program through each supported provider and build system. Needs network: pytest -m network"""
import os
import pathlib
import shutil
import subprocess

import pytest

VCPKG = os.environ.get("VCPKG_ROOT", "")
pytestmark = pytest.mark.network

MAIN = '#include <fmt/core.h>\nint main() { fmt::print("fmt says {}\\n", 42); }\n'
LISTS = """cmake_minimum_required(VERSION 3.25)
project(app CXX)
set(CMAKE_CXX_STANDARD 20)
find_package(fmt CONFIG REQUIRED)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE fmt::fmt)
"""
MESON = """project('app', 'cpp', default_options: ['cpp_std=c++20'])
executable('app', 'main.cpp', dependencies: dependency('fmt', version: '12.1.0'))
"""


@pytest.mark.parametrize("provider, system, needs", [
    ("conan", "cmake", ["conan"]),
    ("vcpkg", "cmake", []),
    ("conan", "meson", ["conan", "meson", "pkg-config"]),
])
def test_provider_and_build_system(ok, environment, tmp_path, provider, system, needs):
    if not all(map(shutil.which, needs)) or (provider == "vcpkg" and not pathlib.Path(VCPKG).is_dir()):
        pytest.skip(f"{provider} with {system} is not installed (vcpkg is found through VCPKG_ROOT)")
    (tmp_path / "main.cpp").write_text(MAIN)
    (tmp_path / "CMakeLists.txt").write_text(LISTS)
    (tmp_path / "meson.build").write_text(MESON)
    (tmp_path / "conanfile.txt").write_text("[requires]\nfmt/12.1.0\n")
    (tmp_path / "vcpkg.json").write_text('{"dependencies": ["fmt"]}')
    home = {"CONAN_HOME": str(tmp_path / "conan")}
    if provider == "conan":
        subprocess.run(["conan", "profile", "detect"], env=environment | home, check=True, capture_output=True)
    choice = ("--provider", provider, "--system", system)
    assert "fmt says 42" in ok("run", *choice, **home)
    assert "0 steps" in ok("build", *choice, **home)


@pytest.mark.parametrize("provider", ["conan", "vcpkg"])
def test_a_new_project_is_the_same_with_every_provider(ok, tmp_path, provider):
    if (provider == "conan" and not shutil.which("conan")) or (provider == "vcpkg" and not pathlib.Path(VCPKG).is_dir()):
        pytest.skip(f"{provider} is not installed (vcpkg is found through VCPKG_ROOT)")
    home = {"CONAN_HOME": str(tmp_path / "conan")}  # empty: anpcx has Conan detect the first profile
    ok("init", "app", "--provider", provider)
    app = tmp_path / "app"
    # spdlog brings the fmt it was made for; Conan refuses another one beside it.
    ok("add", "spdlog", *(["fmt"] if provider == "vcpkg" else []), cwd=app, **home)
    (app / "src/main.cpp").write_text(
        '#include <spdlog/spdlog.h>\nint main() { fmt::print("fmt says {}\\n", 42); }\n')
    assert "fmt says 42" in ok("run", cwd=app, **home)
    assert "configure skipped" in ok("build", cwd=app, **home)
    manifest, lock = (app / "anpcx.toml").read_text(), (app / "anpcx.lock").read_text()

    ok("add", "no-such-package-anywhere", cwd=app, code=1, **home)
    assert (app / "anpcx.toml").read_text() == manifest and (app / "anpcx.lock").read_text() == lock
    ok("sync", "--locked", "--offline", "--refresh", cwd=app, **home)
    ok("add", "zlib", "--no-sync", cwd=app, **home)
    ok("sync", "--locked", cwd=app, code=1, **home)


@pytest.mark.skipif(not pathlib.Path(VCPKG).is_dir(), reason="vcpkg is found through VCPKG_ROOT")
def test_an_existing_vcpkg_project_syncs_with_the_features_it_chooses(ok, tmp_path):
    (tmp_path / "main.cpp").write_text(MAIN)
    (tmp_path / "CMakeLists.txt").write_text(
        LISTS.replace("project(app CXX)", "list(APPEND VCPKG_MANIFEST_FEATURES text)\nproject(app CXX)"))
    (tmp_path / "vcpkg.json").write_text(
        '{"dependencies": [], "features": {"text": {"description": "t", "dependencies": ["fmt"]}}}')
    ok("build", "--locked", code=3)  # nothing pins the versions yet
    ok("lock")
    assert "builtin-baseline" in (tmp_path / "vcpkg.json").read_text()
    ok("sync", "--locked")
    assert "fmt says 42" in ok("run", "--locked")
