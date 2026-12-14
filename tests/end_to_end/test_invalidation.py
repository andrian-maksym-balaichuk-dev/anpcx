"""Changes a build tool alone would miss, and build directories anpcx did not configure."""
import json
import os
import shutil
import subprocess

import pytest

PROBE = """#include <cstdio>
#if __has_include("extra.h")
#include "extra.h"
#else
#define VALUE 0
#endif
int main() { std::printf("%d\\n", VALUE); }
"""


def prints(anpcx, *arguments, **options):
    result = anpcx("run", *arguments, **options)
    assert result.returncode == 0, result.stderr
    return result.stdout.strip()


@pytest.mark.skipif(os.name == "nt", reason="cl lists no search path")
def test_a_header_that_was_only_asked_about_appearing_or_vanishing_rebuilds(anpcx, tmp_path):
    (tmp_path / "one.cpp").write_text(PROBE)
    assert prints(anpcx, "one.cpp") == "0"

    (tmp_path / "extra.h").write_text("#define VALUE 7\n")
    assert prints(anpcx, "one.cpp") == "7"

    (tmp_path / "extra.h").unlink()
    assert prints(anpcx, "one.cpp") == "0"


@pytest.mark.skipif(os.name == "nt", reason="cl lists no search path")
def test_a_probe_alone_is_followed_without_including_it(anpcx, tmp_path):
    (tmp_path / "one.cpp").write_text(
        '#include <cstdio>\nint main() {\n#if __has_include("flag.h")\nstd::puts("1");\n#else\nstd::puts("0");\n#endif\n}\n')
    (tmp_path / "flag.h").write_text("")
    assert prints(anpcx, "one.cpp") == "1"

    (tmp_path / "flag.h").unlink()
    assert prints(anpcx, "one.cpp") == "0"


@pytest.mark.skipif(os.name == "nt", reason="a Clang option")
@pytest.mark.parametrize("name", ["value.h", "sub/value.h"])
def test_a_header_new_in_a_compilers_own_directory_rebuilds(anpcx, tmp_path, name):
    early, late = tmp_path / "early", tmp_path / "late"
    early.mkdir()
    late.mkdir()
    (late / name).parent.mkdir(exist_ok=True)
    (late / name).write_text("#define VALUE 1\n")
    (tmp_path / "one.cpp").write_text(
        f'#include <cstdio>\n#include <{name}>\nint main() {{ std::printf("%d\\n", VALUE); }}\n')
    # Not an option anpcx reads: it learns of the directories only from the compiler.
    flags = f"-cxx-isystem {early} -cxx-isystem {late}"
    if "clang" not in subprocess.run(["c++", "--version"], capture_output=True, text=True).stdout:
        pytest.skip("needs Clang")
    assert prints(anpcx, "one.cpp", CXXFLAGS=flags) == "1"

    (early / name).parent.mkdir(exist_ok=True)  # "sub" did not exist there
    (early / name).write_text("#define VALUE 2\n")
    assert prints(anpcx, "one.cpp", CXXFLAGS=flags) == "2"


@pytest.mark.skipif(os.name == "nt" or shutil.which("ccache", path="/usr/bin:/bin") is not None,
                    reason="needs a POSIX shell and no ccache beside the system compiler")
def test_a_single_file_is_not_compiled_through_sccache(anpcx, environment, tmp_path):
    tool = tmp_path / "bin/sccache"
    tool.parent.mkdir()
    tool.write_text(f'#!/bin/sh\ntouch "{tmp_path}/used"\nexec "$@"\n')
    tool.chmod(0o755)
    (tmp_path / "one.cpp").write_text("int main() {}\n")

    # A PATH without ccache, which would be preferred.
    result = anpcx("run", "one.cpp", PATH=f"{tool.parent}:/usr/bin:/bin")

    assert result.returncode == 0, result.stderr
    assert "not used for single files" in result.stderr
    assert not (tmp_path / "used").exists()


@pytest.mark.skipif(os.name == "nt" or not shutil.which("ninja"), reason="needs Ninja; not on Windows")
def test_steps_are_still_reported_when_ninja_compacts_its_log(anpcx, ok, project):
    ok("build", "--generator", "Ninja", cwd=project)
    log = next((project / ".anpcx/build").glob("*/.ninja_log"))
    lines = log.read_text().splitlines(keepends=True)
    log.write_text("".join(lines + lines[1:] * 60))  # far more records than outputs: Ninja rewrites it
    size = log.stat().st_size
    (project / "lib/st.c").write_text("int st(void) { return 10; }\n")

    result = anpcx("build", "--json", cwd=project)

    assert result.returncode == 0, result.stderr
    assert log.stat().st_size < size, "Ninja did not compact"
    outputs = [step["output"] for step in json.loads(result.stdout)["steps"]]
    assert any("st.c" in output for output in outputs), outputs
    assert not any("sh.cpp" in output for output in outputs), outputs


def test_a_directory_configured_by_hand_is_never_reconfigured_to_list_executables(anpcx, ok, project, tmp_path):
    external = tmp_path / "external"
    subprocess.run(["cmake", "-S", project, "-B", external], check=True, capture_output=True)
    cache = (external / "CMakeCache.txt").stat().st_mtime_ns

    refused = anpcx("run", "--build-dir", str(external), cwd=project)

    assert refused.returncode != 0 and "reconfigure once" in refused.stderr, refused.stderr
    assert (external / "CMakeCache.txt").stat().st_mtime_ns == cache
    assert not (external / ".cmake/api/v1/query").exists()
    ok("inspect", "--build-dir", str(external), cwd=project)
    assert not (external / ".cmake/api/v1/query").exists()
    assert (external / "CMakeCache.txt").stat().st_mtime_ns == cache

    query = external / ".cmake/api/v1/query"
    query.mkdir(parents=True)
    (query / "codemodel-v2").touch()
    subprocess.run(["cmake", external], check=True, capture_output=True)
    cache = (external / "CMakeCache.txt").stat().st_mtime_ns

    result = anpcx("run", "--build-dir", str(external), cwd=project)

    assert result.stdout.strip() == "sum=6", result.stderr
    assert "configure skipped" in result.stderr
    assert (external / "CMakeCache.txt").stat().st_mtime_ns == cache
    assert anpcx("run", "--build-dir", str(external), "--target", "app", cwd=project).stdout.strip() == "sum=6"
