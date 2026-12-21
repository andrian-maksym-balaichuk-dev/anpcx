"""MSBuild projects. msbuild is stood in for by a script that records how it was run and writes the program;
the real one is for Windows, where test_matrix.py's flags are checked by hand."""
import json
import os
import sys

import pytest

pytestmark = pytest.mark.skipif(os.name == "nt", reason="the stand-in is a script")


@pytest.fixture
def tools(tmp_path):
    directory = tmp_path / "bin"
    directory.mkdir()
    script = directory / "msbuild"
    log = directory / "log.json"
    script.write_text(f"""#!{sys.executable}
import json, os, pathlib, subprocess, sys
out = next(a for a in sys.argv if a.startswith('-p:OutDir=')).split('=', 1)[1]
with open({str(log)!r}, 'a') as file:
    file.write(json.dumps({{'argv': sys.argv[1:], 'CL': os.environ.get('CL'), 'LINK': os.environ.get('_LINK_')}}) + '\\n')
program = pathlib.Path(out) / 'app'
program.parent.mkdir(parents=True, exist_ok=True)
subprocess.run(['cc', '-x', 'c', '-o', str(program), '-'], input='int main(void) {{ return 0; }}', text=True, check=True)
""")
    script.chmod(0o755)
    return directory


@pytest.fixture
def project(tmp_path):
    root = tmp_path / "project"
    root.mkdir()
    (root / "app.vcxproj").write_text("<Project/>")
    return root


def calls(tools):
    return [json.loads(line) for line in (tools / "log.json").read_text().splitlines()]


def test_a_project_is_built_into_a_directory_of_anpcx_and_run(ok, project, tools):
    # When it runs in debug
    output = ok("run", "--debug", cwd=project, PATH=str(tools) + os.pathsep + os.environ["PATH"])

    # Then msbuild was given the project, the configuration and where to put the program
    assert output is not None
    argv = calls(tools)[0]["argv"]
    assert argv[0].endswith("app.vcxproj") and "-p:Configuration=Debug" in argv
    assert any(a.startswith("-p:OutDir=") and ".anpcx" in a and a.endswith("/") for a in argv)


def test_a_definition_and_a_target_reach_msbuild(ok, project, tools):
    ok("build", "-DPlatform=x64", "--target", "app", cwd=project, PATH=str(tools) + os.pathsep + os.environ["PATH"])

    argv = calls(tools)[0]["argv"]
    assert "-p:Platform=x64" in argv and "-t:app" in argv


def test_packages_reach_cl_and_the_linker_and_a_change_builds_again(ok, project, tools, tmp_path):
    # Given a module that pkg-config knows
    modules = tmp_path / "pc"
    modules.mkdir()
    (modules / "standin.pc").write_text("Name: standin\nDescription: s\nVersion: 1\nCflags: -DSTANDIN=7\nLibs: -L/stand/in -lstandin\n")
    (project / "anpcx.toml").write_text('[project]\nname = "app"\n[package]\nprovider = "pkg-config"\ndependencies = "anpcx"\n'
                                        '[dependencies]\nstandin = "*"\n')
    environment = {"PATH": str(tools) + os.pathsep + os.environ["PATH"], "PKG_CONFIG_PATH": str(modules)}

    # When it builds, and then the flags change
    ok("build", cwd=project, **environment)
    (modules / "standin.pc").write_text("Name: standin\nDescription: s\nVersion: 2\nCflags: -DSTANDIN=8\nLibs: -L/stand/in -lstandin\n")
    ok("build", cwd=project, **environment)

    # Then cl and the linker were told, in their own words, and the second build was a rebuild
    first, second = calls(tools)
    assert "-DSTANDIN=7" in first["CL"] and "/LIBPATH:/stand/in" in first["LINK"] and "standin.lib" in first["LINK"]
    assert "-t:Rebuild" not in first["argv"] and "-t:Rebuild" in second["argv"]


def test_a_compiler_cache_is_refused(ok, project, tools):
    output = ok("build", "--compiler-cache", "ccache", cwd=project, code=2, PATH=str(tools) + os.pathsep + os.environ["PATH"])

    assert "cannot put a compiler cache" in output
