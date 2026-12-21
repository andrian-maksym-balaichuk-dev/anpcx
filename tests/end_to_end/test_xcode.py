"""Xcode projects. xcodebuild is stood in for by a script that records how it was run and writes the program;
the real one is run by the contract test, which holds a project file, when Xcode is installed."""
import json
import os
import subprocess
import sys

import pytest


@pytest.fixture
def tools(tmp_path):
    directory = tmp_path / "bin"
    directory.mkdir()
    script = directory / "xcodebuild"
    log = directory / "log.json"
    script.write_text(f"""#!{sys.executable}
import json, pathlib, subprocess, sys
symroot = next(a for a in sys.argv if a.startswith('SYMROOT=')).split('=', 1)[1]
configuration = sys.argv[sys.argv.index('-configuration') + 1] if '-configuration' in sys.argv else 'Release'
with open({str(log)!r}, 'a') as file:
    file.write(json.dumps(sys.argv[1:]) + '\\n')
program = pathlib.Path(symroot) / configuration / 'app'
program.parent.mkdir(parents=True, exist_ok=True)
subprocess.run(['cc', '-x', 'c', '-o', str(program), '-'], input='int main(void) {{ return 0; }}', text=True, check=True)
(pathlib.Path(symroot) / 'obj').mkdir(exist_ok=True)
""")
    script.chmod(0o755)
    return directory


@pytest.fixture
def project(tmp_path):
    root = tmp_path / "project"
    (root / "app.xcodeproj").mkdir(parents=True)
    return root


def calls(tools):
    return [json.loads(line) for line in (tools / "log.json").read_text().splitlines()]


@pytest.mark.skipif(os.name == "nt", reason="the stand-in is a script")
def test_a_project_is_built_into_a_directory_of_anpcx_and_run(ok, project, tools):
    output = ok("run", "--release", "-DFOO=1", "--target", "app", cwd=project, PATH=str(tools) + os.pathsep + os.environ["PATH"])

    assert output is not None
    argv = calls(tools)[0]
    assert argv[:3] == ["-project", str(project / "app.xcodeproj"), "-jobs"] or "-project" in argv
    assert "-configuration" in argv and "Release" in argv and "-target" in argv and "FOO=1" in argv
    assert argv[-1] == "build"
    assert any(a.startswith("SYMROOT=") and ".anpcx" in a for a in argv)


@pytest.mark.skipif(os.name == "nt", reason="the stand-in is a script")
def test_packages_become_build_settings(ok, project, tools, tmp_path):
    modules = tmp_path / "pc"
    modules.mkdir()
    (modules / "standin.pc").write_text("Name: standin\nDescription: s\nVersion: 1\nCflags: -DSTANDIN=7\nLibs: -L/stand/in -lstandin\n")
    (project / "anpcx.toml").write_text('[project]\nname = "app"\n[package]\nprovider = "pkg-config"\ndependencies = "anpcx"\n'
                                        '[dependencies]\nstandin = "*"\n')

    ok("build", cwd=project, PATH=str(tools) + os.pathsep + os.environ["PATH"], PKG_CONFIG_PATH=str(modules))

    argv = calls(tools)[0]
    assert "OTHER_CFLAGS=$(inherited) -DSTANDIN=7" in argv
    assert "OTHER_LDFLAGS=$(inherited) -L/stand/in -lstandin" in argv


@pytest.mark.skipif(os.name == "nt", reason="the stand-in is a script")
def test_a_workspace_needs_a_scheme(ok, tmp_path, tools):
    (tmp_path / "app.xcworkspace").mkdir()

    output = ok("build", cwd=tmp_path, code=2, PATH=str(tools) + os.pathsep + os.environ["PATH"])

    assert "name it with --target" in output

