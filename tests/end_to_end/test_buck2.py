"""Buck2 projects. buck2 is stood in for by a script that records how it was run and writes the program:
a real one needs a prelude and toolchains that only the project can bring."""
import json
import os
import subprocess
import sys

import pytest

pytestmark = pytest.mark.skipif(os.name == "nt", reason="the stand-in is a script")


@pytest.fixture
def tools(tmp_path):
    directory = tmp_path / "bin"
    directory.mkdir()
    script = directory / "buck2"
    log = directory / "log.json"
    script.write_text(f"""#!{sys.executable}
import json, pathlib, subprocess, sys
with open({str(log)!r}, 'a') as file:
    file.write(json.dumps(sys.argv[1:]) + '\\n')
if sys.argv[1] == 'targets':
    print(*{str(directory / 'targets')!r} and pathlib.Path({str(directory / 'targets')!r}).read_text().split(), sep='\\n')
elif sys.argv[1] == 'build':
    out = pathlib.Path(sys.argv[sys.argv.index('--out') + 1])
    out.parent.mkdir(parents=True, exist_ok=True)
    subprocess.run(['cc', '-x', 'c', '-o', str(out), '-'], input='int main(void) {{ return 0; }}', text=True, check=True)
""")
    script.chmod(0o755)
    (directory / "targets").write_text("//:app\n")
    return directory


@pytest.fixture
def project(tmp_path):
    root = tmp_path / "project"
    root.mkdir()
    (root / ".buckconfig").write_text("[cells]\nroot = .\n")
    return root


def calls(tools):
    return [json.loads(line) for line in (tools / "log.json").read_text().splitlines()]


def with_tools(tools):
    return {"PATH": str(tools) + os.pathsep + os.environ["PATH"]}


def test_the_only_target_is_built_into_a_directory_of_anpcx_and_run(ok, project, tools):
    ok("run", cwd=project, **with_tools(tools))

    build = next(call for call in calls(tools) if call[0] == "build")
    assert build[1] == "//:app" and build[build.index("--out") + 1].endswith("/buck2/app")
    assert ".anpcx" in build[build.index("--out") + 1]


def test_several_targets_need_a_name(ok, project, tools):
    (tools / "targets").write_text("//:app\n//:lib\n")

    output = ok("build", cwd=project, code=3, **with_tools(tools))

    assert "--target" in output
    ok("build", "--target", "//:lib", cwd=project, **with_tools(tools))


def test_definitions_and_packages_become_configuration(ok, project, tools, tmp_path):
    modules = tmp_path / "pc"
    modules.mkdir()
    (modules / "standin.pc").write_text("Name: standin\nDescription: s\nVersion: 1\nCflags: -DSTANDIN=7\nLibs: -L/stand/in -lstandin\n")
    (project / "anpcx.toml").write_text('[project]\nname = "app"\n[package]\nprovider = "pkg-config"\ndependencies = "anpcx"\n'
                                        '[dependencies]\nstandin = "*"\n')

    ok("build", "-Dsection.key=1", cwd=project, PKG_CONFIG_PATH=str(modules), **with_tools(tools))

    build = next(call for call in calls(tools) if call[0] == "build")
    assert "section.key=1" in build
    assert "cxx.cppflags=-DSTANDIN=7" in build and "cxx.ldflags=-L/stand/in -lstandin" in build


def test_tests_are_buck2s(ok, project, tools):
    ok("test", cwd=project, **with_tools(tools))

    assert ["test", "//..."] == next(call for call in calls(tools) if call[0] == "test")[:2]
