"""Explicit cache selection and statistics with a private sccache server."""
import http.server
import json
import os
import shutil
import socket
import subprocess
import threading

import pytest


def test_a_named_cache_cannot_silently_fall_back(anpcx, project):
    result = anpcx("build", "--compiler-cache", "absent", cwd=project)
    assert result.returncode == 2 and "absent" in result.stderr
    assert not (project / ".anpcx/build").exists()


@pytest.fixture
def sccache(environment, tmp_path):
    if not shutil.which("sccache") or os.name == "nt":
        pytest.skip("needs sccache with a Unix compiler")
    with socket.socket() as probe:
        probe.bind(("127.0.0.1", 0))
        port = str(probe.getsockname()[1])
    for key in list(environment):
        if key.startswith("SCCACHE_"):
            del environment[key]
    environment.update(SCCACHE_SERVER_PORT=port, SCCACHE_DIR=str(tmp_path / "objects"),
                       SCCACHE_CONF=str(tmp_path / "sccache.toml"))
    try:
        yield
    finally:
        subprocess.run(["sccache", "--stop-server"], env=environment, capture_output=True, timeout=15)


def test_sccache_cannot_hide_a_new_header_in_a_single_file(sccache, anpcx, ok, tmp_path):
    (tmp_path / "early").mkdir()
    (tmp_path / "late").mkdir()
    (tmp_path / "late/value.h").write_text("#define VALUE 1\n")
    (tmp_path / "main.cpp").write_text(
        '#include <cstdio>\n#include <value.h>\nint main() { std::printf("%d\\n", VALUE); }\n')
    args = ("run", "main.cpp", "--compiler-cache", "sccache")
    first = anpcx(*args, CXXFLAGS="-Iearly -Ilate")
    assert first.stdout.strip() == "1", first.stderr
    (tmp_path / "early/value.h").write_text("#define VALUE 2\n")
    second = anpcx(*args, CXXFLAGS="-Iearly -Ilate")
    assert second.stdout.strip() == "2", second.stderr
    assert json.loads(ok("cache", "stats", "--json"))["tools"]["sccache"]["compile_requests"] >= 2


@pytest.mark.network
def test_sccache_remote_hits_and_json_counters(sccache, anpcx, environment, project):
    objects = {}

    class Storage(http.server.BaseHTTPRequestHandler):
        def do_PUT(self):
            objects[self.path] = self.rfile.read(int(self.headers["Content-Length"]))
            self.send_response(201)
            self.end_headers()

        def do_GET(self):
            if self.path not in objects:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header("Content-Length", str(len(objects[self.path])))
            self.end_headers()
            self.wfile.write(objects[self.path])

    with http.server.ThreadingHTTPServer(("127.0.0.1", 0), Storage) as server:
        threading.Thread(target=server.serve_forever, daemon=True).start()
        environment.update(SCCACHE_WEBDAV_ENDPOINT=f"http://127.0.0.1:{server.server_port}/",
                           SCCACHE_WEBDAV_DISABLE_CREATE_DIR="true", SCCACHE_WEBDAV_TOKEN="test-only-token")
        try:
            for _ in range(2):
                result = anpcx("build", "--compiler-cache", "sccache", "--generator", "Ninja", "--json", cwd=project)
                assert result.returncode == 0, result.stderr
                assert json.loads(result.stdout)["compilerCache"] == "sccache"
                for obj in (project / ".anpcx/build").rglob("*.o"):
                    obj.unlink()
            report = anpcx("cache", "stats", "--json")
            assert "test-only-token" not in report.stdout + report.stderr
            stats = json.loads(report.stdout)["tools"]["sccache"]
            assert objects and sum(stats["cache_hits"]["counts"].values()) > 0, stats
        finally:
            server.shutdown()
