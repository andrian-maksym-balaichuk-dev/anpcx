"""The real Conan provider with a throwaway Conan home. Needs Conan 2 and network: pytest -m network"""
import shutil
import subprocess

import pytest

pytestmark = [pytest.mark.network, pytest.mark.skipif(not shutil.which("conan"), reason="Conan is not installed")]

USES_FMT = '#include <fmt/core.h>\nint main() { fmt::print("fmt says {}\\n", 42); }\n'
RAN_CONAN = "Install finished"


@pytest.fixture
def environment(environment, tmp_path):
    values = environment | {"CONAN_HOME": str(tmp_path / "conan")}
    subprocess.run(["conan", "profile", "detect"], env=values, check=True, capture_output=True)
    return values


def app_with_fmt(ok, tmp_path, name):
    ok("init", name)
    ok("add", "fmt", cwd=tmp_path / name)
    (tmp_path / name / "src/main.cpp").write_text(USES_FMT)
    return tmp_path / name


def test_dependencies_are_installed_once_and_shared(ok, environment, tmp_path):
    app = app_with_fmt(ok, tmp_path, "app")
    ok("sync", cwd=app)
    assert (app / "anpcx.lock").is_file()
    assert RAN_CONAN not in ok("sync", cwd=app), "unchanged"

    twin = app_with_fmt(ok, tmp_path, "twin")
    assert RAN_CONAN not in ok("sync", cwd=twin), "a second project with the same dependencies"
    assert (twin / "anpcx.lock").read_bytes() == (app / "anpcx.lock").read_bytes()
    assert RAN_CONAN in ok("sync", "--refresh", cwd=twin)

    with (tmp_path / "conan/global.conf").open("a") as configuration:
        configuration.write("# touched\n")
    assert RAN_CONAN in ok("sync", cwd=twin), "changed Conan configuration"
    assert RAN_CONAN not in ok("sync", cwd=twin)
    assert RAN_CONAN in ok("sync", cwd=twin, CONAN_LOG_LEVEL="status")

    assert "fmt says 42" in ok("run", cwd=app)
    again = ok("build", cwd=app)
    assert "configure skipped" in again and RAN_CONAN not in again

    ok("sync", "--locked", "--offline", cwd=app)
    assert "-- fmt " in ok("tree", "--locked", "--offline", cwd=app)
    assert "resolved by Conan" in ok("why", "fmt", cwd=app)
    ok("add", "zlib", "--no-sync", cwd=app)
    refused = ok("sync", "--locked", cwd=app, code=1)  # --locked must not accept a new dependency
    assert "conan" in refused.lower()
    ok("remove", "zlib", "--no-sync", cwd=app)
    ok("sync", "--locked", cwd=app)


def test_single_files_share_environments(ok, environment, tmp_path):
    (tmp_path / "s.cpp").write_text(USES_FMT)
    assert "fmt says 42" in ok("run", "s.cpp", "--with", "fmt")
    offline = ok("run", "s.cpp", "--with", "fmt", "--offline")
    assert "fmt says 42" in offline and RAN_CONAN not in offline

    (tmp_path / "t.cpp").write_text('// /// script\n// [dependencies]\n// fmt = "*"\n// ///\n' + USES_FMT)
    inline = ok("run", "t.cpp")
    assert "fmt says 42" in inline and RAN_CONAN not in inline

    subprocess.run(["conan", "remove", "fmt/*", "-c"], env=environment, check=True, capture_output=True)
    removed = ok("run", "s.cpp", "--with", "fmt")
    assert "fmt says 42" in removed and RAN_CONAN in removed, "a removed package is reinstalled"


def test_an_existing_conan_project_stays_clean(ok, tmp_path):
    project = tmp_path / "ex"
    project.mkdir()
    (project / "main.cpp").write_text(USES_FMT)
    (project / "conanfile.txt").write_text("[requires]\nfmt/[*]\n")
    (project / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.20)\nproject(ex CXX)\nset(CMAKE_CXX_STANDARD 17)\n"
        "find_package(fmt REQUIRED)\nadd_executable(ex main.cpp)\ntarget_link_libraries(ex PRIVATE fmt::fmt)\n")

    def git(*arguments):
        command = ["git", "-c", "user.name=t", "-c", "user.email=t@example.invalid", *arguments]
        return subprocess.run(command, cwd=project, check=True, capture_output=True, text=True).stdout

    git("init", "-q")
    git("add", ".")
    git("commit", "-qm", "initial")

    ok("sync", cwd=project)
    assert git("status", "--porcelain") == ""
    assert "fmt says 42" in ok("run", cwd=project)
    assert git("status", "--porcelain") == ""


def test_requirements_that_disagree_are_resolved_by_conan(ok, tmp_path):
    ok("init", "both")
    app = tmp_path / "both"
    ok("add", "fmt", "spdlog", cwd=app)  # the newest fmt is not the one spdlog asks for
    (app / "src/main.cpp").write_text(
        '#include <spdlog/spdlog.h>\nint main() { fmt::print("fmt says {}\\n", 42); spdlog::info("ok"); }\n')
    assert "fmt says 42" in ok("run", cwd=app)
    ok("sync", "--locked", "--offline", "--refresh", cwd=app)

    before = (app / "anpcx.toml").read_bytes(), (app / "anpcx.lock").read_bytes()
    refused = ok("add", "fmt@5.3.0", cwd=app, code=1)
    assert "ask for fmt@" in refused and "left as it was" in refused
    assert before == ((app / "anpcx.toml").read_bytes(), (app / "anpcx.lock").read_bytes())

    ok("add", "fmt@11.0.2", cwd=app)  # an older spdlog accepts it
    assert "fmt/11.0.2" in (app / "anpcx.lock").read_text()
    ok("sync", "--locked", "--refresh", cwd=app)
