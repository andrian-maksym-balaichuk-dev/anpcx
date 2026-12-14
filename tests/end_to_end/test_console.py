"""What scripts and agents rely on: one JSON document, stable error codes, previews that change nothing."""
import json
import shutil
import subprocess

import pytest


def document(anpcx, *arguments, code=0, **options):
    result = anpcx(*arguments, "--json", **options)
    assert result.returncode == code, result.stdout + result.stderr
    assert "\x1b" not in result.stdout + result.stderr
    parsed = json.loads(result.stdout)  # nothing but the document
    assert parsed["schema"] == 1
    return parsed


def tree(root):
    return {str(p.relative_to(root)): p.stat().st_mtime_ns for p in root.rglob("*")}


@pytest.mark.parametrize("arguments", [
    ["version"], ["support"], ["inspect"], ["doctor"], ["plan"], ["build"], ["profile", "build"],
    ["why", "--configuration"], ["sync"], ["lock"], ["update"], ["tree"], ["clean"], ["cache", "clean"],
])
def test_every_json_command_prints_one_versioned_document(anpcx, ok, tmp_path, arguments):
    ok("init", "app")

    # doctor says 3 when a tool it needs is missing, and still prints its document.
    result = anpcx(*arguments, "--json", cwd=tmp_path / "app")

    assert result.returncode in (0, 3) if arguments == ["doctor"] else result.returncode == 0, result.stderr
    assert json.loads(result.stdout)["schema"] == 1
    assert "\x1b" not in result.stdout


@pytest.mark.parametrize("arguments, exit_code, code", [
    (["build", "--nonsense"], 2, "unknown-option"),
    (["nonsense"], 2, "unknown-command"),
    (["build"], 3, "no-project"),
    (["run", "--dry-run"], 2, "usage"),
])
def test_a_failure_is_a_document_with_a_stable_code(anpcx, arguments, exit_code, code):
    error = document(anpcx, *arguments, code=exit_code)["error"]

    assert (error["code"], error["exitCode"]) == (code, exit_code)
    assert error["message"]


def test_a_failed_compilation_keeps_the_compilers_message_and_a_code(anpcx, ok, tmp_path):
    ok("init", "app")
    (tmp_path / "app/src/main.cpp").write_text("int main( {\n")

    result = anpcx("build", "--json", cwd=tmp_path / "app")

    assert result.returncode == 1
    assert json.loads(result.stdout)["error"]["code"] == "build-failed"
    assert "main.cpp" in result.stderr


def test_a_missing_tool_is_told_apart(anpcx, ok, tmp_path):
    ok("init", "app")

    error = document(anpcx, "build", cwd=tmp_path / "app", code=3, PATH=str(tmp_path))["error"]

    assert error["code"] == "tool-not-found", error


@pytest.mark.parametrize("command", ["run", "test", "add", "env", "init"])
def test_json_is_refused_where_there_is_no_document(anpcx, command):
    assert document(anpcx, command, code=2)["error"]["code"] == "usage"


def test_previews_change_nothing(ok, anpcx, tmp_path):
    ok("init", "app")
    app = tmp_path / "app"
    before = tree(app)
    document(anpcx, "plan", cwd=app)
    assert tree(app) == before

    ok("build", cwd=app)
    before = tree(app)
    removed = document(anpcx, "clean", "--dry-run", cwd=app)["removed"]
    assert removed and tree(app) == before
    cache = tree(tmp_path / "cache") if (tmp_path / "cache").exists() else {}
    assert "would clear" in ok("cache", "clean", "--dry-run")
    assert (tree(tmp_path / "cache") if cache else {}) == cache


@pytest.mark.parametrize("shell", ["bash", "zsh"])
def test_completions_load_in_the_shell_and_name_every_option(ok, tmp_path, shell):
    if not shutil.which(shell):
        pytest.skip(f"{shell} is not installed")
    script = ok("completions", shell)
    (tmp_path / "completions").write_text(script)
    setup = "autoload -U compinit; compinit -u -D; " if shell == "zsh" else ""

    subprocess.run([shell, "-c", f"{setup}source {tmp_path / 'completions'}"], check=True)

    help_text = ok("help")
    for name in ("build", "run", "completions", "--dry-run", "--json", "--with"):
        assert name in help_text and name in script


def test_every_completed_option_is_accepted(ok, anpcx):
    words = ok("completions", "bash").split("'")[1].split()
    for option in (word for word in words if word.startswith("--")):
        # Some are topics, valid only after `why`.
        replies = [anpcx(command, option).stderr for command in ("help", "why")]
        assert not all("unknown option" in reply for reply in replies), option


def test_an_unknown_shell_is_a_usage_error(ok):
    ok("completions", "tcsh", code=2)
