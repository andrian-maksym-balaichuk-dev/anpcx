"""icecc and BuildCache as compiler launchers, stood in for by scripts that run the compiler themselves."""
import os
import shutil
import sys

import pytest

pytestmark = pytest.mark.skipif(os.name == "nt" or not shutil.which("cmake"), reason="needs cmake and scripts that run as programs")


@pytest.fixture
def project(tmp_path):
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.20)\nproject(d CXX)\nadd_executable(app main.cpp)\n")
    (tmp_path / "main.cpp").write_text("int main() { return 0; }\n")
    return tmp_path


def launcher(directory, name):
    directory.mkdir(exist_ok=True)
    script = directory / name
    script.write_text(f"#!{sys.executable}\nimport os, sys\n"
                      f"open({str(directory / (name + '.log'))!r}, 'a').write(sys.argv[1] + '\\n')\n"
                      "os.execvp(sys.argv[1], sys.argv[1:])\n")
    script.chmod(0o755)
    return directory


def rules(project):
    cache = next((project / ".anpcx").rglob("CMakeCache.txt")).parent
    return "".join(path.read_text() for path in cache.rglob("*.ninja"))


@pytest.mark.parametrize("name", ["icecc", "buildcache"])
def test_a_named_launcher_runs_the_compiler(ok, project, tmp_path, name):
    # Given a launcher on PATH
    bin = launcher(tmp_path / "bin", name)

    # When the build names it
    ok("build", "--compiler-cache", name, cwd=project, PATH=str(bin) + os.pathsep + os.environ["PATH"])

    # Then CMake was given it, and it compiled
    assert f"bin/{name} " in rules(project)
    assert (bin / f"{name}.log").read_text().strip()


def test_icecc_is_not_chosen_by_itself(ok, project, tmp_path):
    bin = launcher(tmp_path / "bin", "icecc")

    ok("build", cwd=project, PATH=str(bin) + os.pathsep + os.environ["PATH"])

    assert "bin/icecc " not in rules(project)
