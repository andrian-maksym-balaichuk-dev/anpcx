"""What [providers.*] promises, against the real Conan and vcpkg: pytest -m network"""
import json
import os
import pathlib
import platform
import secrets
import shutil
import socket
import subprocess
import time
import urllib.request

import pytest

VCPKG = os.environ.get("VCPKG_ROOT", "")
needs_conan = pytest.mark.skipif(not shutil.which("conan"), reason="Conan is not installed")
needs_vcpkg = pytest.mark.skipif(not pathlib.Path(VCPKG).is_dir(), reason="vcpkg is found through VCPKG_ROOT")
pytestmark = pytest.mark.network
RAN_CONAN = "Install finished"


@pytest.fixture
def conan(environment, tmp_path):
    """A throwaway Conan home with a detected profile; returns a way to run Conan in it."""
    values = environment | {"CONAN_HOME": str(tmp_path / "conan")}

    def run(*arguments):
        return subprocess.run(["conan", *arguments], env=values, check=True, capture_output=True, text=True).stdout

    run("profile", "detect")
    environment["CONAN_HOME"] = values["CONAN_HOME"]
    return run


def project(directory, toml):
    (directory / "src").mkdir(parents=True)
    (directory / "src/main.cpp").write_text("int main() {}\n")
    (directory / "anpcx.toml").write_text(f'[project]\nname = "{directory.name}"\n{toml}')
    return directory


@needs_conan
def test_a_clash_that_needs_more_than_seven_attempts_is_resolved(ok, conan, tmp_path):
    recipe = tmp_path / "recipes/conanfile.py"
    recipe.parent.mkdir()
    recipe.write_text("from conan import ConanFile\nclass C(ConanFile):\n    pass\n")
    for version in ("1.0", "2.0"):
        conan("export", str(recipe), "--name=shared", f"--version={version}")
    for release in range(1, 11):  # only the oldest release goes with shared/1.0
        recipe.write_text("from conan import ConanFile\nclass A(ConanFile):\n"
                          f'    requires = "shared/{"1.0" if release == 1 else "2.0"}"\n')
        conan("export", str(recipe), "--name=newer", f"--version={release}.0")
    app = project(tmp_path / "app", '[dependencies]\nnewer = "*"\nshared = "1.0"\n[providers.conan]\nremotes = []\n')

    ok("lock", cwd=app)

    locked = (app / "anpcx.lock").read_text()
    assert "newer/1.0" in locked and "shared/1.0" in locked
    (app / "anpcx.toml").write_text((app / "anpcx.toml").read_text() + "conflict-attempts = 2\n")
    (app / "anpcx.lock").unlink()
    assert "conflict-attempts" in ok("lock", cwd=app, code=1)


@needs_conan
def test_included_and_templated_profiles_are_reused_until_an_input_changes(ok, conan, tmp_path):
    profiles = tmp_path / "conan/profiles"
    (profiles / "detected").write_text((profiles / "default").read_text())
    (profiles / "extra").write_text("[conf]\nuser.anpcx:note={{ os.getenv('NOTE', 'none') }}\n")
    (profiles / "default").write_text("include(detected)\ninclude(extra)\n")
    app = project(tmp_path / "app", '[dependencies]\nfmt = "12.1.0"\n[providers.conan]\nprofile-inputs = ["env:NOTE"]\n')

    ok("sync", cwd=app, NOTE="one")

    assert RAN_CONAN not in ok("sync", cwd=app, NOTE="one")
    if os.name == "posix" and shutil.which("ninja") and shutil.which("make"):
        assert RAN_CONAN not in ok("build", "--generator", "Ninja", "--target", "app", cwd=app, NOTE="one")
        assert RAN_CONAN not in ok("build", "--generator", "Unix Makefiles", "--target", "all", cwd=app, NOTE="one")
    assert RAN_CONAN in ok("sync", cwd=app, NOTE="two")
    with (profiles / "detected").open("a") as nested:
        nested.write("\n[conf]\nuser.anpcx:other=1\n")
    assert RAN_CONAN in ok("sync", cwd=app, NOTE="two")


@needs_conan
def test_a_default_profile_of_another_compiler_is_refused(ok, conan, tmp_path):
    profile = tmp_path / "conan/profiles/default"
    profile.write_text("[settings]\nos=Linux\narch=x86_64\ncompiler=gcc\ncompiler.version=14\n"
                       "compiler.libcxx=libstdc++11\nbuild_type=Release\n")
    if "clang" not in subprocess.run([os.environ.get("CXX", "c++"), "--version"], capture_output=True,
                                     text=True).stdout:
        pytest.skip("needs a Clang to differ from the profile's GCC")
    app = project(tmp_path / "app", '[dependencies]\nfmt = "12.1.0"\n')

    assert "names gcc" in ok("sync", cwd=app, code=1)


@needs_conan
def test_remotes_are_managed_by_conan_without_printing_secrets(ok, conan, tmp_path):
    index = tmp_path / "index"
    (index / "recipes").mkdir(parents=True)

    ok("conan", "remote", "add", "mine", str(index), "--type=local-recipes-index")
    assert "mine" in ok("conan", "remote", "list")
    ok("conan", "remote", "update", "mine", "--index=0")
    ok("conan", "remote", "add", "server", "http://127.0.0.1:9")
    failed = ok("conan", "remote", "login", "server", "somebody", "-p", "hunter2", code=1)
    assert "hunter2" not in failed
    ok("conan", "remote", "remove", "mine")
    assert "mine" not in ok("conan", "remote", "list")


@pytest.fixture
def server(tmp_path):
    """A `conan_server` of our own that only one user may read: (url, user, password)."""
    program = os.environ.get("CONAN_SERVER") or shutil.which("conan_server")
    if not program:
        pytest.skip("needs conan_server (pip install conan-server)")
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
    user, password = "tester", secrets.token_hex(12)
    directory = tmp_path / "server"
    directory.mkdir()
    (directory / "server.conf").write_text(
        f"[server]\njwt_secret: {secrets.token_hex(16)}\njwt_expire_minutes: 120\nssl_enabled: False\n"
        f"port: {port}\nhost_name: localhost\nauthorize_timeout: 1800\ndisk_storage_path: ./data\n"
        f"disk_authorize_timeout: 1800\nupdown_secret: {secrets.token_hex(16)}\n"
        f"[write_permissions]\n*/*@*/*: {user}\n[read_permissions]\n*/*@*/*: {user}\n[users]\n{user}: {password}\n")
    with (tmp_path / "server.log").open("w") as log:
        process = subprocess.Popen([program, "--server_dir", str(directory)], stdout=log, stderr=log)
    url = f"http://127.0.0.1:{port}"
    try:
        for _ in range(100):
            try:
                urllib.request.urlopen(url + "/v1/ping", timeout=1)
                break
            except OSError:
                time.sleep(0.1)
        yield url, user, password
    finally:
        process.terminate()
        process.wait(timeout=30)


@needs_conan
def test_a_private_remote_takes_a_login_and_credentials_from_the_environment(ok, conan, server, tmp_path):
    url, user, password = server
    recipe = tmp_path / "recipes/conanfile.py"
    recipe.parent.mkdir()
    recipe.write_text("from conan import ConanFile\nclass C(ConanFile):\n    pass\n")
    conan("export", str(recipe), "--name=private", "--version=1.0")
    ok("conan", "remote", "add", "mine", url)
    ok("conan", "remote", "login", "mine", user, "-p", password)
    ok("conan", "upload", "private/1.0", "-r=mine", "-c")
    conan("remove", "private/1.0", "-c")
    ok("conan", "remote", "logout", "mine")
    app = project(tmp_path / "app", '[dependencies]\nprivate = "1.0"\n[providers.conan]\nremotes = ["mine"]\n')

    refused = ok("sync", cwd=app, code=1, CONAN_NON_INTERACTIVE="1")
    said = ok("sync", cwd=app, CONAN_NON_INTERACTIVE="1", CONAN_LOGIN_USERNAME_MINE=user,
              CONAN_PASSWORD_MINE=password)

    assert password not in refused and password not in said
    assert password not in "".join(f.read_text(errors="ignore") for f in app.rglob("*") if f.is_file())


@needs_vcpkg
def test_port_features_and_overrides_reach_vcpkg(ok, tmp_path):
    app = project(tmp_path / "app", '[package]\nprovider = "vcpkg"\n[dependencies]\nnlohmann-json = "*"\n'
                                    '[providers.vcpkg.ports.nlohmann-json]\nfeatures = ["diagnostics"]\n')

    ok("sync", cwd=app)

    status = next((app / ".anpcx").rglob("vcpkg/status")).read_text()
    assert "Feature: diagnostics" in status
    assert "diagnostics" in (app / "anpcx.lock").read_text()
    ok("sync", "--locked", "--offline", cwd=app)


@needs_vcpkg
def test_a_vcpkg_json_keeps_its_format_and_builds_offline_from_the_cache(ok, executable, environment, tmp_path):
    authored = '{\n    "dependencies": [ "fmt" ]\n}\n'
    (tmp_path / "vcpkg.json").write_text(authored)
    (tmp_path / "main.cpp").write_text("#include <fmt/core.h>\nint main() { fmt::print(\"{}\", 42); }\n")
    (tmp_path / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nset(CMAKE_CXX_STANDARD 20)\n"
        "find_package(fmt CONFIG REQUIRED)\nadd_executable(app main.cpp)\n"
        "target_link_libraries(app PRIVATE fmt::fmt)\n")

    ok("lock")
    pinned = (tmp_path / "vcpkg.json").read_text()
    baseline = json.loads(pinned)["builtin-baseline"]
    assert pinned == authored.replace("{", f'{{\n    "builtin-baseline": "{baseline}",', 1)
    ok("update")
    assert (tmp_path / "vcpkg.json").read_text() == pinned

    ok("build")  # fills the binary cache
    ok("sync", "--frozen")
    shutil.rmtree(tmp_path / ".anpcx")
    assert "42" in ok("run", "--frozen")
    if shutil.which("sandbox-exec"):  # macOS: the same with the network really gone
        shutil.rmtree(tmp_path / ".anpcx")
        offline = ["sandbox-exec", "-p", "(version 1)(allow default)(deny network-outbound (remote ip))"]
        assert subprocess.run([*offline, "curl", "-s", "https://github.com"]).returncode != 0
        ran = subprocess.run([*offline, executable, "run", "--frozen"], cwd=tmp_path, env=environment,
                             capture_output=True, text=True)
        assert ran.returncode == 0 and "42" in ran.stdout, ran.stdout + ran.stderr
    ok("run")  # online again, with CMake's own vcpkg run back on
    assert (tmp_path / "vcpkg.json").read_text() == pinned

    shutil.rmtree(tmp_path / ".anpcx")
    empty = tmp_path / "no-binaries"
    empty.mkdir()
    ok("build", "--frozen", code=1, VCPKG_DEFAULT_BINARY_CACHE=str(empty))


@needs_conan
@pytest.mark.parametrize("configuration", ["Debug", "Release"])
def test_a_preset_toolchain_applies_together_with_conans(ok, conan, tmp_path, configuration):
    (tmp_path / "main.cpp").write_text("#include <fmt/core.h>\nint main() { fmt::print(\"{}\", MINE); }\n")
    (tmp_path / "conanfile.txt").write_text("[requires]\nfmt/12.1.0\n")
    (tmp_path / "mine.cmake").write_text("add_compile_definitions(MINE=42)\n")
    (tmp_path / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nset(CMAKE_CXX_STANDARD 20)\n"
        "find_package(fmt REQUIRED)\nadd_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE fmt::fmt)\n")
    (tmp_path / "CMakePresets.json").write_text(json.dumps({"version": 6, "configurePresets": [
        {"name": "own", "generator": "Ninja", "binaryDir": "${sourceDir}/out", "toolchainFile": "mine.cmake",
         "cacheVariables": {"CMAKE_BUILD_TYPE": configuration}}]}))

    assert "42" in ok("run", "--preset", "own")


@needs_vcpkg
def test_sync_installs_the_features_the_build_was_configured_with(ok, tmp_path):
    (tmp_path / "vcpkg.json").write_text(json.dumps(
        {"dependencies": [], "features": {"json": {"description": "x", "dependencies": ["nlohmann-json"]}}}))
    (tmp_path / "main.cpp").write_text("#include <nlohmann/json.hpp>\nint main() {}\n")
    (tmp_path / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nfind_package(nlohmann_json CONFIG REQUIRED)\n"
        "add_executable(app main.cpp)\ntarget_link_libraries(app PRIVATE nlohmann_json::nlohmann_json)\n")
    ok("lock")
    ok("build", "-DVCPKG_MANIFEST_FEATURES=json")
    status = next((tmp_path / ".anpcx").rglob("vcpkg/status"))

    ok("sync")  # without the -D: what the last configure had still holds

    assert "Package: nlohmann-json\n" in status.read_text()
    assert "purge ok not-installed" not in status.read_text()


@needs_conan
@pytest.mark.parametrize("mode", ["legacy", "native"])
@pytest.mark.parametrize("owner", ["provider", "anpcx"])
def test_build_and_dependency_ownership_are_independent_and_frozen_writes_nothing(ok, conan, tmp_path, mode, owner):
    app = project(tmp_path / "app", f'mode = "{mode}"\n[package]\ndependencies = "{owner}"\n'
                                    '[dependencies]\nfmt = "12.1.0"\n')
    (app / "src/main.cpp").write_text("#include <fmt/core.h>\nint main() { fmt::print(\"{}\", 42); }\n")
    (app / "conanfile.txt").write_text("[requires]\nfmt/12.1.0\n")
    (app / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.25)\nproject(app CXX)\nset(CMAKE_CXX_STANDARD 20)\n"
        "find_package(fmt REQUIRED)\nadd_executable(app src/main.cpp)\ntarget_link_libraries(app PRIVATE fmt::fmt)\n")

    ok("lock", cwd=app)
    ok("sync", cwd=app)  # --frozen may only use what is here
    authored = {name: (app / name).read_bytes() for name in ("anpcx.toml", "conanfile.txt", "anpcx.lock")}
    assert "42" in ok("run", "--frozen", cwd=app)

    assert {name: (app / name).read_bytes() for name in authored} == authored
    if VCPKG and pathlib.Path(VCPKG).is_dir() and owner == "anpcx" and mode == "native":
        ok("lock", "--provider", "vcpkg", cwd=app)  # another provider's pins stand beside Conan's
        assert (app / "anpcx.lock").read_bytes() == authored["anpcx.lock"]
        assert (app / "anpcx.vcpkg.lock").is_file()


def git(directory, *arguments):
    identity = ["-c", "user.name=t", "-c", "user.email=t@example.invalid", "-c", "commit.gpgsign=false"]
    return subprocess.run(["git", "-C", str(directory), *identity, *arguments], check=True, capture_output=True,
                          text=True).stdout.strip()


class Registry:
    """A vcpkg registry in a local git repository, with one header-only port."""

    def __init__(self, path):
        self.path, self.versions = path, []
        path.mkdir()
        git(path, "init", "--quiet")

    def release(self, version):
        port = self.path / "ports/hello"
        port.mkdir(parents=True, exist_ok=True)
        (port / "vcpkg.json").write_text(json.dumps({"name": "hello", "version": version}))
        (port / "portfile.cmake").write_text(
            'file(WRITE "${CURRENT_PACKAGES_DIR}/include/hello.h" "#define HELLO 42\\n")\n'
            'file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "none")\n'
            'file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/usage" "  find_package(Hello CONFIG REQUIRED)\\n'
            '  target_link_libraries(main PRIVATE Hello::hello)\\n")\n')
        git(self.path, "add", "ports")
        git(self.path, "commit", "--quiet", "-m", "port " + version)
        self.versions.append({"version": version, "port-version": 0,
                              "git-tree": git(self.path, "rev-parse", "HEAD:ports/hello")})
        database = self.path / "versions"
        (database / "h-").mkdir(parents=True, exist_ok=True)
        (database / "h-/hello.json").write_text(json.dumps({"versions": self.versions}))
        (database / "baseline.json").write_text(
            json.dumps({"default": {"hello": {"baseline": version, "port-version": 0}}}))
        git(self.path, "add", "versions")
        git(self.path, "commit", "--quiet", "-m", "release " + version)
        return git(self.path, "rev-parse", "HEAD")


@needs_vcpkg
def test_a_custom_registry_an_overlay_and_a_triplet_reach_vcpkg(ok, tmp_path):
    registry = Registry(tmp_path / "registry")
    baseline = registry.release("1.0")
    host = subprocess.run([str(pathlib.Path(VCPKG) / "vcpkg"), "z-print-config"], capture_output=True, text=True)
    triplet = json.loads(host.stdout)["host-triplet"]
    app = project(tmp_path / "app", '[package]\nprovider = "vcpkg"\n[dependencies]\nhello = ">=1.0"\nlocal = "*"\n'
                                    f'[providers.vcpkg]\ntriplet = "{triplet}"\noverlay-ports = ["overlay"]\n'
                                    'overlay-inputs = ["env:PORT_SETTING"]\n'
                                    '[[providers.vcpkg.registries]]\nkind = "git"\n'
                                    f'repository = "{registry.path}"\nbaseline = "{baseline}"\npackages = ["hello"]\n')
    overlay = app / "overlay/local"
    overlay.mkdir(parents=True)
    (overlay / "vcpkg.json").write_text('{"name": "local", "version": "1.0"}')
    (overlay / "portfile.cmake").write_text(
        (registry.path / "ports/hello/portfile.cmake").read_text().replace("hello.h", "local.h")
        .replace("Hello", "Local"))

    ok("sync", cwd=app)

    status = next((app / ".anpcx").rglob("vcpkg/status")).read_text()
    assert "Package: hello\n" in status and "Package: local\n" in status
    ok("sync", "--frozen", cwd=app)
    if os.name == "posix":
        calls = tmp_path / "processes"
        ok("sync", cwd=app, ANPCX_SPAWN_LOG=str(calls))
        assert not calls.exists() or "vcpkg" not in calls.read_text()
        ok("sync", cwd=app, ANPCX_SPAWN_LOG=str(calls), PORT_SETTING="changed")
        assert "vcpkg" in calls.read_text()


@needs_vcpkg
def test_update_moves_only_a_registrys_baseline_in_an_authored_configuration(ok, tmp_path):
    registry = Registry(tmp_path / "registry")
    first = registry.release("1.0")
    (tmp_path / "vcpkg.json").write_text('{\n    "dependencies": [ "hello" ]\n}\n')
    configuration = ('{\n  "default-registry": null,\n  "registries": [\n    { "kind": "git", "repository": "' + str(registry.path) +
                     f'",\n      "baseline": "{first}", "packages": [ "hello" ] }}\n  ]\n}}\n')
    (tmp_path / "vcpkg-configuration.json").write_text(configuration)
    (tmp_path / "CMakeLists.txt").write_text("cmake_minimum_required(VERSION 3.25)\nproject(app NONE)\n")
    second = registry.release("1.1")

    ok("update")

    assert (tmp_path / "vcpkg-configuration.json").read_text() == configuration.replace(first, second)
    ok("sync")
    ok("sync", "--frozen")
    assert "Version: 1.1\n" in next((tmp_path / ".anpcx").rglob("vcpkg/status")).read_text()


@needs_conan
def test_a_package_header_edited_in_place_reaches_single_files_and_cmake(anpcx, ok, conan, tmp_path):
    recipe = tmp_path / "pkg"
    recipe.mkdir()
    (recipe / "value.h").write_text("#define VALUE 1\n")
    (recipe / "conanfile.py").write_text(
        "from conan import ConanFile\nfrom conan.tools.files import copy\n"
        "class V(ConanFile):\n    name = 'value'\n    version = '1.0'\n    exports_sources = 'value.h'\n"
        "    def package(self):\n        copy(self, 'value.h', self.source_folder, self.package_folder + '/include')\n"
        "    def package_info(self):\n        self.cpp_info.bindirs = []\n        self.cpp_info.libdirs = []\n")
    conan("create", str(recipe))
    source = '#include <cstdio>\n#include <value.h>\nint main() { std::printf("%d\\n", VALUE); }\n'
    (tmp_path / "one.cpp").write_text(source)
    app = project(tmp_path / "app", '[dependencies]\nvalue = "1.0"\n[providers.conan]\nremotes = []\n')
    (app / "src/main.cpp").write_text(source)

    consumers = [lambda: anpcx("run", "one.cpp", "--with", "value@1.0"), lambda: anpcx("run", cwd=app)]
    if shutil.which("meson") and shutil.which("pkg-config"):
        meson = tmp_path / "meson"
        meson.mkdir()
        (meson / "main.cpp").write_text(source)
        (meson / "conanfile.txt").write_text("[requires]\nvalue/1.0\n")
        (meson / "meson.build").write_text(
            "project('app', 'cpp')\nexecutable('app', 'main.cpp', dependencies: dependency('value'))\n")
        consumers.append(lambda: anpcx("run", cwd=meson))

    def check(expected):
        for run in consumers:
            result = run()
            assert result.returncode == 0 and result.stdout == expected, result.stderr

    check("1\n")
    header = next((tmp_path / "conan/p").rglob("p/include/value.h"))
    header.write_text("#define VALUE 2\n")  # the manifest still describes the old content

    check("2\n")
    previous = header.stat()
    header.write_text("#define VALUE 3\n")
    os.utime(header, ns=(previous.st_atime_ns, previous.st_mtime_ns))
    result = anpcx("run", "one.cpp", "--with", "value@1.0")
    assert result.returncode == 1 and "value.h" in result.stderr, result.stderr


@needs_conan
@pytest.mark.skipif(platform.system() != "Darwin" or platform.machine() != "arm64", reason="Apple silicon")
def test_preset_cross_compiles_with_a_conan_host_profile(ok, conan, tmp_path):
    if not shutil.which("lipo"):
        pytest.skip("requires a macOS SDK")
    profiles = tmp_path / "conan/profiles"
    (profiles / "intel").write_text((profiles / "default").read_text().replace("arch=armv8", "arch=x86_64"))
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "app"\n[providers.conan]\nprofile-host = "intel"\n')
    (tmp_path / "conanfile.txt").write_text("[requires]\n")
    (tmp_path / "mine.cmake").write_text('set(CMAKE_OSX_ARCHITECTURES "x86_64")\nadd_compile_definitions(MINE=42)\n')
    (tmp_path / "main.cpp").write_text("static_assert(MINE == 42);\nint main() {}\n")
    (tmp_path / "CMakeLists.txt").write_text(
        'cmake_minimum_required(VERSION 3.25)\nproject(cross CXX)\nif(NOT CMAKE_TOOLCHAIN_FILE MATCHES "conan_toolchain")\n'
        'message(FATAL_ERROR "missing Conan toolchain")\nendif()\nadd_executable(cross main.cpp)\n')
    (tmp_path / "CMakePresets.json").write_text(json.dumps({"version": 6, "configurePresets": [
        {"name": "base", "hidden": True, "toolchainFile": "${sourceDir}/mine.cmake"},
        {"name": "intel", "inherits": "base", "generator": "Ninja", "cacheVariables": {"CMAKE_BUILD_TYPE": "Release"}}]}))
    ok("build", "--preset", "intel")
    binary = next(p for p in (tmp_path / ".anpcx/build").rglob("cross") if p.is_file())
    assert subprocess.check_output(["lipo", "-archs", binary], text=True).strip() == "x86_64"
