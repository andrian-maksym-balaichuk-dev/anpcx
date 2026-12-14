"""inspect, why, bench and optimize on each build system, and tree on each provider."""
import hashlib
import json
import os
import pathlib
import shutil

import pytest

SYSTEMS = ["cmake", "meson"]


def tree(root):
    """Every file of the project with its contents."""
    return {str(path.relative_to(root)): hashlib.sha256(path.read_bytes()).hexdigest()
            for path in root.rglob("*") if path.is_file() and "cache" not in path.relative_to(root).parts}


@pytest.fixture(params=SYSTEMS)
def app(tmp_path, request):
    if request.param == "meson" and not shutil.which("meson"):
        pytest.skip("needs Meson")
    root = tmp_path / "app"
    root.mkdir()
    (root / "main.cpp").write_text("int main() {}\n")
    if request.param == "cmake":
        (root / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nadd_executable(app main.cpp)\n")
    else:
        (root / "meson.build").write_text("project('app', 'cpp')\nexecutable('app', 'main.cpp')\n")
    return root, request.param


def test_inspect_reads_only(anpcx, ok, app, tmp_path):
    root, system = app
    before = tree(root)

    report = json.loads(anpcx("inspect", "--json", cwd=root, ANPCX_SPAWN_LOG=str(tmp_path / "spawned")).stdout)

    assert system in report["kind"].lower(), report
    assert tree(root) == before and not (root / ".anpcx").exists()
    assert not (tmp_path / "spawned").exists() or not (tmp_path / "spawned").read_text()


def test_why_says_what_a_build_would_redo_and_does_none_of_it(ok, app):
    root, system = app
    assert "not been configured" in ok("why", "--rebuild", cwd=root)
    assert not list(root.rglob("build.ninja"))
    ok("build", cwd=root)
    (root / "main.cpp").write_text("int main() { return 0; }\n")
    before = tree(root)

    explained = ok("why", "--rebuild", cwd=root)

    assert "Ninja's own reasons" in explained and "main.cpp" in explained, explained
    assert tree(root) == before, "explaining built something"
    assert system in ok("why", "--system", cwd=root).lower()


def test_bench_measures_a_real_build(anpcx, ok, app):
    root, _ = app

    report = json.loads(anpcx("bench", "build", "--scenario", "noop", "--runs", "2", "--json", cwd=root).stdout)

    assert len(report["samples"]) == 2 and report["failures"] == 0, report


def test_optimize_writes_anpcx_toml_only_when_told(ok, tmp_path):
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "app"\n[build]\ncache = false\n')
    (tmp_path / "src").mkdir()
    (tmp_path / "src/main.cpp").write_text("int main() {}\n")
    if not (shutil.which("ccache") or shutil.which("sccache")):
        pytest.skip("no compiler cache")
    before = (tmp_path / "anpcx.toml").read_bytes()

    assert "cache-off" in ok("optimize", "--build")
    assert (tmp_path / "anpcx.toml").read_bytes() == before

    ok("optimize", "--apply", "cache-off")

    assert "cache = true" in (tmp_path / "anpcx.toml").read_text()


@pytest.mark.network
@pytest.mark.parametrize("provider", ["conan", "vcpkg"])
def test_tree_and_why_show_the_real_graph(ok, tmp_path, provider):
    ready = shutil.which("conan") if provider == "conan" else pathlib.Path(os.environ.get("VCPKG_ROOT", "none")).is_dir()
    if not ready:
        pytest.skip(f"{provider} is not set up")
    extra = {"CONAN_HOME": str(tmp_path / "conan")} if provider == "conan" else {}
    if provider == "conan":
        import subprocess
        subprocess.run(["conan", "profile", "detect"], env=os.environ | extra, check=True, capture_output=True)
    (tmp_path / "anpcx.toml").write_text(
        f'[project]\nname = "app"\n[package]\nprovider = "{provider}"\ndependencies = "anpcx"\n[dependencies]\nspdlog = "*"\n')
    (tmp_path / "src").mkdir()
    (tmp_path / "src/main.cpp").write_text("int main() {}\n")

    graph = ok("tree", **extra)

    assert "spdlog" in graph and "fmt" in graph, graph
    assert "spdlog" in ok("why", "fmt", **extra)
