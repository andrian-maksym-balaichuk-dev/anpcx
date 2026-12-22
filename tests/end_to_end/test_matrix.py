"""Every dependency source with every build system `support --json` says it works with. Needs network."""
import json
import os
import pathlib
import shutil
import subprocess

import pytest

VCPKG = os.environ.get("VCPKG_ROOT", "")
AVAILABLE = {
    "conan": bool(shutil.which("conan")),
    "vcpkg": pathlib.Path(VCPKG).is_dir() and bool(shutil.which("pkg-config")),
    "pkg-config": bool(shutil.which("pkg-config") or shutil.which("pkgconf")),
    "conda": any(shutil.which(name) for name in ("micromamba", "mamba", "conda")),
    "pixi": bool(shutil.which("pixi")),
    "xrepo": bool(shutil.which("xrepo")),
    "spack": bool(shutil.which("spack")),
    "nix": bool(shutil.which("nix")),
    "none": True,
}
# What the registry is expected to say; the first test fails when the two part.
PAIRS = [(provider, system) for provider in ("conan", "vcpkg") for system in ("cmake", "meson", "make", "ninja-build", "qmake", "autotools", "xmake", "premake", "msbuild", "xcode", "buck2", "direct")]
# pkg-config gives compiler flags only, to the systems that run plain commands.
PAIRS += [("pkg-config", system) for system in ("make", "ninja-build", "qmake", "autotools", "xmake", "premake", "msbuild", "xcode", "buck2", "direct")]
# Installed prefixes reach CMake by a toolchain file and the rest by pkg-config; xrepo prints flags only.
PAIRS += [(provider, system) for provider in ("conda", "pixi", "spack", "nix")
          for system in ("cmake", "make", "ninja-build", "qmake", "autotools", "xmake", "premake", "msbuild", "xcode", "buck2", "direct")]
PAIRS += [("xrepo", system) for system in ("make", "ninja-build", "qmake", "autotools", "xmake", "premake", "msbuild", "xcode", "buck2", "direct")]
ZLIB = ("conda", "pixi", "xrepo", "spack", "nix")
CONFIGURATIONS = {"debug": ["--debug"], "release": ["--release"], "multi": ["--generator", "Ninja Multi-Config", "--release"]}
# A compiled library and one of headers only, by provider: the dependency names, the source and what it prints.
CXX = {
    "conan": (["fmt", "stb"], '#include <fmt/core.h>\n#include <stb_image.h>\n'
              'int main() { fmt::print("ran {}\\n", STBI_VERSION > 0); }\n', "ran true"),
    "vcpkg": (["fmt", "stb"], '#include <fmt/core.h>\n#include <stb_image.h>\n'
              'int main() { fmt::print("ran {}\\n", STBI_VERSION > 0); }\n', "ran true"),
    "pkg-config": (["zlib"], '#include <cstdio>\n#include <zlib.h>\nint main() { std::printf("ran %d\\n", zlibVersion() != nullptr); }\n', "ran 1"),
    **{name: (["zlib"], '#include <cstdio>\n#include <zlib.h>\nint main() { std::printf("ran %d\\n", zlibVersion() != nullptr); }\n',
              "ran 1") for name in ZLIB},
    "none": ([], '#include <cstdio>\nint main() { std::puts("ran true"); }\n', "ran true"),
}
C = {name: (["zlib"], '#include <stdio.h>\n#include <zlib.h>\nint main(void) { printf("ran %d\\n", zlibVersion() != 0); return 0; }\n',
            "ran 1") for name in ("conan", "vcpkg", "pkg-config", *ZLIB)}
C["none"] = ([], '#include <stdio.h>\nint main(void) { puts("ran 1"); return 0; }\n', "ran 1")
CMAKE_PACKAGES = {"fmt": ("fmt", "fmt::fmt"), "zlib": ("ZLIB", "ZLIB::ZLIB")}


@pytest.fixture(scope="module")
def conan_home(tmp_path_factory):
    home = tmp_path_factory.mktemp("conan-home")
    if AVAILABLE["conan"]:
        subprocess.run(["conan", "profile", "detect"], env=os.environ | {"CONAN_HOME": str(home)}, check=True, capture_output=True)
    return home


@pytest.fixture
def environment(environment, conan_home):
    return environment | {"CONAN_HOME": str(conan_home)}


def test_the_registry_says_what_this_file_tests(ok):
    components = json.loads(ok("support", "--json"))
    said = {(provider["id"], system) for provider in components["providers"] for system in provider["worksWith"]}

    assert said == set(PAIRS)


def write(root, provider, system, language):
    """An anpcx.toml project, or a single file for direct compilation; returns the command that runs it."""
    dependencies, source, _ = (CXX if language == "cxx" else C)[provider]
    main = "main.cpp" if language == "cxx" else "main.c"
    table = "".join(f'{name} = "*"\n' for name in dependencies)
    if system == "direct" and provider == "pixi":
        pytest.skip("a single file has no pixi.toml")
    if system == "direct":
        metadata = "".join(f"// {line}\n" for line in ("[dependencies]\n" + table).splitlines()) if dependencies else ""
        (root / main).write_text(f"// /// script\n{metadata}// ///\n{source}")
        return ["run", main, "--provider", provider]
    (root / "src").mkdir(exist_ok=True)
    (root / "src" / main).write_text(source)
    if system == "make":
        compiler = "$(CXX)" if language == "cxx" else "$(CC)"
        (root / "Makefile").write_text(f"app: src/{main}\n\t{compiler} $(CPPFLAGS) -o app src/{main} $(LDLIBS)\n")
    manifest = f'[project]\nname = "app"\n[package]\nprovider = "{provider}"\ndependencies = "anpcx"\n[dependencies]\n{table}'
    if provider == "none":
        manifest = '[project]\nname = "app"\n'
    if provider == "pixi":
        # pixi has its own manifest, so anpcx.toml declares nothing.
        manifest = '[project]\nname = "app"\n'
        if system == "cmake":
            # anpcx.toml declares nothing to link, so the project says it itself.
            name = "CXX" if language == "cxx" else "C"
            (root / "CMakeLists.txt").write_text(
                f"cmake_minimum_required(VERSION 3.25)\nproject(app {name})\nfind_package(ZLIB REQUIRED)\n"
                f"add_executable(app src/{main})\ntarget_link_libraries(app ZLIB::ZLIB)\n")
        (root / "pixi.toml").write_text('[workspace]\nname = "app"\nchannels = ["conda-forge"]\nplatforms = ["osx-arm64", "linux-64"]\n'
                                        '[dependencies]\nzlib = "*"\n')
    (root / "anpcx.toml").write_text(manifest)
    if system == "scons":
        (root / "SConstruct").write_text(f"Program('app', 'src/{main}')\n")
    if system == "premake":
        kind = "C++" if language == "cxx" else "C"
        (root / "premake5.lua").write_text(f'workspace "app"\n  configurations {{ "Debug", "Release" }}\nproject "app"\n  kind "ConsoleApp"\n  language "{kind}"\n  files {{ "src/{main}" }}\n')
    if system == "bazel":
        macro = "cc_binary"
        (root / "MODULE.bazel").write_text('bazel_dep(name = "rules_cc", version = "0.2.8")\n')
        (root / ".bazelrc").write_text("startup --max_idle_secs=5\n")
        (root / "BUILD.bazel").write_text(f'load("@rules_cc//cc:defs.bzl", "{macro}")\n{macro}(name = "app", srcs = ["src/{main}"])\n')
    if system == "xmake":
        (root / "xmake.lua").write_text(f'add_rules("mode.debug", "mode.release")\ntarget("app")\n  set_kind("binary")\n  add_files("src/{main}")\n')
    if system == "autotools":
        macro = "AC_PROG_CXX" if language == "cxx" else "AC_PROG_CC"
        (root / "configure.ac").write_text(f"AC_INIT([app], [1])\nAM_INIT_AUTOMAKE([foreign subdir-objects])\n{macro}\nAC_CONFIG_FILES([Makefile])\nAC_OUTPUT\n")
        (root / "Makefile.am").write_text(f"bin_PROGRAMS = app\napp_SOURCES = src/{main}\n")
    if system == "qmake":
        (root / "app.pro").write_text(f"CONFIG += console\nCONFIG -= app_bundle qt\nTARGET = app\nSOURCES += src/{main}\n")
    if system == "ninja-build":
        compiler = "$${CXX:-c++}" if language == "cxx" else "$${CC:-cc}"
        (root / "build.ninja").write_text(
            f"rule compile\n  command = {compiler} $$CPPFLAGS -o $out $in $$LDLIBS\nbuild app: compile src/{main}\ndefault app\n")
    return ["run", "--system", system] + ([] if provider != "none" else ["--provider", "none"])


@pytest.mark.network
@pytest.mark.parametrize("language", ["cxx", "c"])
@pytest.mark.parametrize("provider, system", PAIRS + [("none", "cmake"), ("none", "meson"), ("none", "make"), ("none", "ninja-build"), ("none", "qmake"), ("none", "autotools"), ("none", "xmake"), ("none", "bazel"), ("none", "premake"), ("none", "scons"), ("none", "direct")])
def test_a_pair_builds_and_runs_debug_and_release(ok, tmp_path, provider, system, language):
    if not AVAILABLE[provider]:
        pytest.skip(f"{provider} is not set up")
    if system in ("msbuild", "xcode", "buck2"):
        pytest.skip(f"{system} needs a project file of its own: test_{system}.py covers the flags")
    command = write(tmp_path, provider, system, language)
    expected = (CXX if language == "cxx" else C)[provider][2]
    names = ["debug", "release"] + (["multi"] if system == "cmake" else [])

    for name in names:
        assert expected in ok(*command, *CONFIGURATIONS[name]), name


# A project's own manifest, which the provider reads as it is.
NATIVE = {
    "conanfile.txt": "[requires]\nfmt/[*]\n[generators]\n{generators}\n",
    "conanfile.py": ("from conan import ConanFile\n\n\nclass App(ConanFile):\n    settings = 'os', 'compiler', 'build_type', 'arch'\n"
                     "    generators = '{python}'\n\n    def requirements(self):\n        self.requires('fmt/[*]')\n"),
    "vcpkg.json": '{{"dependencies": ["fmt"]}}',
}


@pytest.mark.network
@pytest.mark.parametrize("manifest, system", [("conanfile.txt", "cmake"), ("conanfile.py", "cmake"),
                                              ("conanfile.txt", "meson"), ("vcpkg.json", "cmake")])
def test_a_projects_own_manifest_builds_with_its_own_build_file(ok, tmp_path, manifest, system):
    if not AVAILABLE["vcpkg" if manifest == "vcpkg.json" else "conan"]:
        pytest.skip("the provider is not set up")
    generators = {"cmake": ("CMakeDeps\nCMakeToolchain", "CMakeDeps', 'CMakeToolchain"),
                  "meson": ("PkgConfigDeps\nMesonToolchain", "PkgConfigDeps', 'MesonToolchain")}[system]
    (tmp_path / manifest).write_text(NATIVE[manifest].format(generators=generators[0], python=generators[1]))
    (tmp_path / "main.cpp").write_text('#include <fmt/core.h>\nint main() { fmt::print("ran {}\\n", 1); }\n')
    if system == "cmake":
        (tmp_path / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nfind_package(fmt CONFIG REQUIRED)\n"
            "add_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE fmt::fmt)\n")
    else:
        (tmp_path / "meson.build").write_text(
            "project('app', 'cpp', default_options: ['cpp_std=c++20'])\nexecutable('app', 'main.cpp', dependencies: dependency('fmt'))\n")

    assert "ran 1" in ok("run")
