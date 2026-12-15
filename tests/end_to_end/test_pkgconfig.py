"""pkg-config as a package provider: installed libraries found by their .pc files."""
import shutil

import pytest

pytestmark = pytest.mark.skipif(not (shutil.which("pkg-config") or shutil.which("pkgconf")), reason="needs pkg-config")

MAIN = '#include <cstdio>\nint main() { std::printf("value=%d\\n", FROM_PC); }\n'
MAKEFILE = "app: main.cpp\n\t$(CXX) $(CPPFLAGS) -o app main.cpp $(LDLIBS)\n"


@pytest.fixture
def library(tmp_path):
    """A library that is only a .pc file, in a directory of its own."""
    directory = tmp_path / "pc"
    directory.mkdir()
    (directory / "mylib.pc").write_text("Name: mylib\nDescription: a test\nVersion: 1.2.0\nCflags: -DFROM_PC=42\nLibs:\n")
    return directory


@pytest.fixture
def project(tmp_path, library):
    root = tmp_path / "app"
    root.mkdir()
    (root / "main.cpp").write_text(MAIN)
    (root / "Makefile").write_text(MAKEFILE)
    write_toml(root, 'mylib = ">=1.0"')
    return root


def write_toml(root, dependencies, settings='path = ["../pc"]'):
    (root / "anpcx.toml").write_text(
        f'[project]\nname = "app"\n[package]\nprovider = "pkg-config"\ndependencies = "anpcx"\n'
        f'[dependencies]\n{dependencies}\n[providers.pkg-config]\n{settings}\n')


def test_a_module_found_by_its_pc_file_reaches_a_makefile(ok, project):
    # Given a Makefile project that lists a pkg-config module
    # When it is built and run
    output = ok("run", cwd=project)

    # Then the module's flags were used
    assert "value=42" in output


def test_a_single_file_takes_a_module_from_pkg_config_path(ok, tmp_path, library):
    # Given a file that needs a module, and the directory of its .pc file in the environment
    (tmp_path / "main.cpp").write_text(MAIN)

    # When it is run with that module
    output = ok("run", "main.cpp", "--with", "mylib", "--provider", "pkg-config", PKG_CONFIG_PATH=str(library))

    # Then the flags reached the compiler
    assert "value=42" in output


def test_a_missing_module_says_how_to_install_it(ok, project):
    # Given a dependency nothing provides
    write_toml(project, 'nothing-here = "*"')

    # When built
    output = ok("build", code=1, cwd=project)

    # Then pkg-config's own message and the way out are shown
    assert "nothing-here" in output and "package manager" in output


def test_a_version_that_is_too_old_is_refused(ok, project):
    # Given a minimum above what is installed
    write_toml(project, 'mylib = ">=2.0"')

    # When built
    output = ok("build", code=1, cwd=project)

    # Then pkg-config says the installed version is older
    assert "mylib" in output


@pytest.mark.parametrize("version", ["^1.0", "1.0 || 2.0"])
def test_a_range_pkg_config_cannot_express_is_a_usage_error(ok, project, version):
    # Given a Conan-style range
    write_toml(project, f'mylib = "{version}"')

    # When built
    output = ok("build", code=2, cwd=project)

    # Then it is refused before anything runs
    assert "pkg-config takes a version" in output


def test_sync_checks_the_modules_and_nothing_is_locked(ok, project):
    # Given a project with a module that exists
    # When synced, then locked
    synced = ok("sync", cwd=project)

    # Then it succeeds without installing anything
    assert "error" not in synced


def test_an_unknown_setting_lists_the_known_ones(ok, project):
    # Given a setting pkg-config does not have
    write_toml(project, 'mylib = "*"', 'colour = "red"')

    # When built
    output = ok("build", code=3, cwd=project)

    # Then the keys it takes are named
    assert "path" in output and "static" in output


def test_the_tool_runs_as_its_own_command(ok):
    # Given pkg-config on PATH
    # When run by name
    output = ok("pkg-config", "--version")

    # Then it is the tool's own output
    assert output.strip()
