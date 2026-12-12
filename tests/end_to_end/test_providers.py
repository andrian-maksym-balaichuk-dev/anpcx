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
