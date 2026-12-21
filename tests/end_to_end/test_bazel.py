"""Bazel projects: built by bazel in its own output directory. The first run downloads rules_cc."""
import shutil
import subprocess

import pytest

pytestmark = [pytest.mark.network,
              pytest.mark.skipif(not (shutil.which("bazel") or shutil.which("bazelisk")), reason="needs bazel")]

BUILD = """load("@rules_cc//cc:defs.bzl", "cc_binary", "cc_test")
cc_binary(name = "app", srcs = ["main.cpp"])
cc_test(name = "check", srcs = ["main.cpp"])
"""
MAIN = """#include <cstdio>
#ifndef GREETING
#define GREETING 1
#endif
int main() { std::printf("from bazel %d\\n", GREETING); return 0; }
"""


@pytest.fixture
def project(tmp_path):
    (tmp_path / "MODULE.bazel").write_text('bazel_dep(name = "rules_cc", version = "0.2.8")\n')
    (tmp_path / ".bazelrc").write_text("startup --max_idle_secs=5\n")
    (tmp_path / "BUILD.bazel").write_text(BUILD)
    (tmp_path / "main.cpp").write_text(MAIN)
    yield tmp_path
    subprocess.run(["bazel", "shutdown"], cwd=tmp_path, capture_output=True)


def test_a_bazel_project_builds_runs_and_tests(ok, project):
    # Given a module with a program and a test
    # When it is run and tested
    ok("build", cwd=project)
    ran = ok("run", "--target", "app", cwd=project)
    tested = ok("test", cwd=project)

    # Then bazel did the work without leaving links in the sources
    assert "from bazel 1" in ran
    assert "1 test passes" in tested
    assert not list(project.glob("bazel-*"))
