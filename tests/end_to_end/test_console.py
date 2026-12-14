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


# The keys every document of a command has, beside "schema", and their types.
SCHEMAS = {
    "version": {"version": str},
    "support": {"providers": list, "systems": list, "generators": list, "compilerCaches": list, "compilers": list,
                "host": str},
    "inspect": {},
    "doctor": {"tools": dict},
    "plan": {"project": str, "system": str, "provider": str, "generator": str, "compiler": str, "compilerCache": str,
             "buildType": str, "notes": list},
    "build": {"buildDirectory": str, "configured": bool, "dependenciesInstalled": bool, "dependencySeconds": float,
              "configureSeconds": float, "buildSeconds": float, "compilerCache": (str, type(None)),
              "cacheHits": (int, type(None)), "cacheMisses": (int, type(None)), "peakChildMemoryKiB": int,
              "steps": (list, type(None))},
    "why --configuration": {"decisions": list, "rebuild": list},
    "sync": {"dependencies": (int, type(None)), "buildType": (str, type(None))},
    "lock": {"lockfile": (str, type(None))},
    "tree": {"nodes": list},
    "clean": {"removed": list, "dryRun": bool},
    "cache clean": {"cache": str, "dryRun": bool, "kept": int},
    "optimize": {"recommendations": list},
    "toolchain list": {"toolchains": list},
}
SCHEMAS["profile build"] = SCHEMAS["build"]
SCHEMAS["update"] = SCHEMAS["lock"]


@pytest.mark.parametrize("command", SCHEMAS)
def test_every_json_command_prints_one_versioned_document(anpcx, ok, tmp_path, command):
    ok("init", "app")

    # doctor says 3 when a tool it needs is missing, and still prints its document.
    result = anpcx(*command.split(), "--json", cwd=tmp_path / "app")

    assert result.returncode == 0 or (command == "doctor" and result.returncode == 3), result.stderr
    parsed = json.loads(result.stdout)
    assert parsed.pop("schema") == 1
    assert "\x1b" not in result.stdout
    for key, kind in SCHEMAS[command].items():
        assert isinstance(parsed[key], kind), (key, parsed.get(key))
    if SCHEMAS[command]:
        assert set(parsed) == set(SCHEMAS[command]), "a key was added or removed: check JsonSchema"


@pytest.mark.parametrize("arguments", [["help"], ["cmake", "--version"], []])
def test_nothing_but_a_document_reaches_stdout_when_json_is_asked(anpcx, arguments):
    result = anpcx("--json", *arguments)

    assert result.returncode == 2
    assert json.loads(result.stdout)["error"]["code"] == "usage"


def test_an_error_in_anpcx_toml_names_its_line(anpcx, tmp_path):
    (tmp_path / "anpcx.toml").write_text('[project]\nname = "a"\nnonsense = 1\n')

    error = document(anpcx, "build", code=3)["error"]

    assert error["code"] == "invalid-manifest" and error["location"] == {"file": "anpcx.toml", "line": 3}, error


def test_a_pair_and_a_target_that_do_not_exist_have_codes(anpcx, ok, tmp_path):
    ok("init", "app")
    app = tmp_path / "app"
    (app / "vcpkg.json").write_text("{}")
    (app / "meson.build").write_text("project('x', 'cpp')\n")
    pair = document(anpcx, "build", "--mode", "legacy", "--system", "meson", "--provider", "vcpkg", cwd=app, code=4)

    assert pair["error"]["code"] == "incompatible-components", pair
    (app / "meson.build").unlink()
    missing = anpcx("run", "--target", "nothing", cwd=app)
    assert missing.returncode != 0 and "nothing" in missing.stderr


@pytest.mark.parametrize("shell", ["fish", "powershell"])
def test_the_scripts_that_cannot_be_loaded_here_name_the_same_words(ok, shell):
    script, reference = ok("completions", shell), ok("completions", "bash").split("'")[1].split()
    for word in reference:
        assert word.removeprefix("--") in script, word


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
