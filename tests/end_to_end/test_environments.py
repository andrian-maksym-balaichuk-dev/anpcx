"""Named environments: going back to one reuses what it built."""
import os

import pytest

MANIFEST = """[project]
name = "app"

[environments.release]
configuration = "release"

[environments.wrapped]
compiler = "{compiler}"
"""


@pytest.fixture
def project(tmp_path):
    compiler = tmp_path / "wrapped-c++"
    # anpcx takes the C compiler from beside the C++ one.
    for path, real in ((compiler, "c++"), (tmp_path / "wrapped-cc", "cc")):
        path.write_text(f'#!/bin/sh\nexec {real} "$@"\n')
        path.chmod(0o755)
    root = tmp_path / "app"
    (root / "src").mkdir(parents=True)
    (root / "src/main.cpp").write_text("int main() {}\n")
    (root / "anpcx.toml").write_text(MANIFEST.format(compiler=compiler.as_posix()))
    return root


@pytest.mark.skipif(os.name == "nt", reason="the stand-in compiler is a POSIX shell script")
def test_switching_back_reuses_the_environment(anpcx, ok, project):
    def build(*arguments):
        return ok("build", *arguments, cwd=project, CC="", CXX="")

    def directories():
        return sorted(path.name for path in (project / ".anpcx/build").iterdir())

    assert "configure skipped" not in build()
    first = directories()
    for name in ("release", "wrapped"):
        assert "configure skipped" not in build("--env", name)
    all_of_them = directories()

    for arguments in ((), ("--env", "release"), ("--env", "wrapped")):
        assert "configure skipped" in build(*arguments), arguments
    assert directories() == all_of_them

    ok("clean", "--env", "wrapped", cwd=project, CC="", CXX="")
    assert len(directories()) == len(all_of_them) - 1
    assert set(first) <= set(directories())
    assert anpcx("build", "--env", "missing", cwd=project).returncode == 2
    assert anpcx("doctor", "--env", "release", cwd=project).returncode == 2
