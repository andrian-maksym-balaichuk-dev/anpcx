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
    version = subprocess.run([os.environ.get("CXX", "c++"), "--version"], capture_output=True, text=True)
    option = "-cxx-isystem " if "clang" in version.stdout else "-Wp,-isystem,"
    flags = f"{option}{early} {option}{late}"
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


@pytest.mark.skipif(not shutil.which("ninja"), reason="needs Ninja")
@pytest.mark.parametrize("generator", ["Ninja", "Ninja Multi-Config"])
def test_steps_are_still_reported_when_ninja_compacts_its_log(anpcx, ok, project, generator):
    ok("build", "--generator", generator, cwd=project)
    log = next((project / ".anpcx/build").glob("*/.ninja_log"))
    lines = log.read_text().splitlines(keepends=True)
    log.write_text("".join(lines + lines[1:] * 60))  # far more records than outputs: Ninja rewrites it
    size = log.stat().st_size
    (project / "lib/st.c").write_text("int st(void) { return 10; }\n")

    result = anpcx("build", "--generator", generator, "--json", cwd=project)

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


def test_a_probe_reached_through_an_alias_is_rechecked(anpcx, tmp_path):
    (tmp_path / "one.cpp").write_text("#define AVAILABLE __has_include\n" + PROBE.replace("__has_include", "AVAILABLE"))
    assert prints(anpcx, "one.cpp") == "0"
    (tmp_path / "extra.h").write_text("#define VALUE 5\n")
    assert prints(anpcx, "one.cpp") == "5"
    (tmp_path / "extra.h").unlink()
    assert prints(anpcx, "one.cpp") == "0"


@pytest.mark.skipif(os.name == "nt", reason="GNU-style include_next")
def test_include_next_and_script_tool_environment(anpcx, tmp_path):
    for name in ("early", "middle", "late"):
        (tmp_path / name).mkdir()
    (tmp_path / "early/value.h").write_text("#include_next <value.h>\n")
    (tmp_path / "late/value.h").write_text("#define VALUE 1\n")
    (tmp_path / "one.cpp").write_text(
        '// /// script\n// [systems.direct]\n// env = { CXXFLAGS = "-Iearly -Imiddle -Ilate" }\n// ///\n'
        '#include <cstdio>\n#include <value.h>\nint main() { std::printf("%d\\n", VALUE); }\n')
    assert prints(anpcx, "one.cpp") == "1"
    (tmp_path / "middle/value.h").write_text("#define VALUE 2\n")
    assert prints(anpcx, "one.cpp") == "2"


@pytest.mark.skipif(os.name != "nt", reason="MSVC environment")
@pytest.mark.parametrize("variable", ["CL", "_CL_", "INCLUDE"])
def test_cl_search_order_and_forced_include(anpcx, tmp_path, environment, variable):
    early, late = tmp_path / "early č", tmp_path / "late č"
    early.mkdir()
    late.mkdir()
    (late / "value.h").write_text("#define VALUE 1\n")
    (tmp_path / "one.cpp").write_text('#include <cstdio>\nint main() { std::printf("%d\\n", VALUE); }\n')
    flags = {"CL": "/FIvalue.h"}
    if variable == "INCLUDE":
        flags["INCLUDE"] = f'{early};{late};{environment.get("INCLUDE", "")}'
    else:
        flags[variable] = flags.get(variable, "") + f' /I"{early}" /I"{late}"'
    assert prints(anpcx, "one.cpp", **flags) == "1"
    (early / "value.h").write_text("#define VALUE 2\n")
    assert prints(anpcx, "one.cpp", **flags) == "2"


@pytest.mark.skipif(not shutil.which("ninja"), reason="needs Ninja")
@pytest.mark.parametrize("system", ["cmake", "meson"])
@pytest.mark.parametrize("cache", [None, "ccache", "sccache"])
def test_strict_headers_rebuild_on_shadowing(anpcx, tmp_path, system, cache):
    if not shutil.which(system) or (cache and not shutil.which(cache)):
        pytest.skip("missing build or cache tool")
    (tmp_path / "early").mkdir()
    (tmp_path / "late").mkdir()
    (tmp_path / "late/value.h").write_text("#define VALUE 1\n")
    (tmp_path / "main.cpp").write_text(
        '#include <cstdio>\n#include <value.h>\nint main() { std::printf("%d\\n", VALUE); }\n')
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "app"\n[generators.ninja]\nstrict-headers = true\n')
    if system == "cmake":
        (tmp_path / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nadd_executable(app main.cpp)\n"
            "target_include_directories(app PRIVATE early late)\n")
    else:
        (tmp_path / "meson.build").write_text(
            "project('app', 'cpp')\nexecutable('app', 'main.cpp', include_directories: ['early', 'late'])\n")
    options = ["--compiler-cache", cache] if cache else ["--no-cache"]
    assert prints(anpcx, *options) == "1"
    (tmp_path / "early/value.h").write_text("#define VALUE 2\n")
    assert prints(anpcx, *options) == "2"


def test_native_project_source_set_is_checked_without_cmake_globs(anpcx, ok, tmp_path):
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "app"\n')
    src = tmp_path / "src"
    src.mkdir()
    (src / "main.cpp").write_text("int main() {}\n")
    ok("build")
    generated = next((tmp_path / ".anpcx").rglob("gen/CMakeLists.txt"))
    stamp = generated.stat().st_mtime_ns
    assert not json.loads(anpcx("build", "--json").stdout)["configured"]
    assert generated.stat().st_mtime_ns == stamp
    extra = src / "nested/extra.cpp"
    extra.parent.mkdir()
    extra.write_text("#error new source\n")
    assert anpcx("build").returncode != 0
    extra.unlink()
    ok("build")


def test_component_settings_follow_files_and_environment_without_recording_the_values(anpcx, tmp_path):
    (tmp_path / "anpcx.toml").write_text(
        '[project]\nname = "app"\n[systems.cmake.env]\nVALUE = { file = "setting" }\nOTHER = { from-env = "INPUT" }\n')
    (tmp_path / "CMakeLists.txt").write_text(
        'cmake_minimum_required(VERSION 3.25)\nproject(app NONE)\nmessage(STATUS "seen $ENV{VALUE} $ENV{OTHER}")\n')
    assert anpcx("build").returncode != 0
    (tmp_path / "setting").write_text("first-value\n")
    result = anpcx("build", INPUT="second-value")
    assert result.returncode == 0 and "seen first-value second-value" in result.stdout + result.stderr
    for record in (tmp_path / ".anpcx").rglob("*environment"):
        assert "first-value" not in record.read_text() and "second-value" not in record.read_text()
    (tmp_path / "setting").write_text("third-value")
    result = anpcx("build", INPUT="fourth-value")
    assert result.returncode == 0 and "seen third-value fourth-value" in result.stdout + result.stderr


def test_strict_headers_belongs_only_to_ninja(anpcx, ok, tmp_path):
    help_text = ok("--help")
    assert "--compiler-cache NAME" in help_text and "--strict-headers" not in help_text
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(example NONE)\n")
    for section, value in (("systems.cmake", "true"), ("generators.ninja", '"yes"')):
        (tmp_path / "anpcx.toml").write_text(f'[project]\nname = "app"\n[{section}]\nstrict-headers = {value}\n')
        result = anpcx("build")
        assert result.returncode != 0 and "strict-headers" in result.stderr, result.stderr


@pytest.mark.skipif(not shutil.which("ninja"), reason="needs Ninja")
def test_strict_headers_leaves_an_external_dependency_log_alone(anpcx, tmp_path):
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "app"\n[generators.ninja]\nstrict-headers = true\n')
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(example NONE)\n")
    external = tmp_path / "external"
    subprocess.run(["cmake", "-G", "Ninja", "-S", tmp_path, "-B", external], check=True, capture_output=True)
    log = external / ".ninja_deps"
    log.write_bytes(b"external")
    result = anpcx("build", "--build-dir", str(external))
    assert result.returncode != 0 and "strict-headers" in result.stderr, result.stderr
    assert log.read_bytes() == b"external"
