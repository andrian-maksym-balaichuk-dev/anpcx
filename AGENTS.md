# Agent notes

C++23 CLI that drives CMake, Ninja, ccache and Conan. CMake 3.25+, GoogleTest, nlohmann/json.
Style: [.clang-format](.clang-format), [.clang-tidy](.clang-tidy) and [.editorconfig](.editorconfig).

## Layout

- `src/<module>/`: headers and sources together. See [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md).
- `tests/unit/<module>/`: `<Unit>Test.cpp`, one folder per `src/` module; fixtures in `tests/fixtures/`.
- `tests/contract/`: what every registered component must do.
- `tests/end_to_end/`: pytest against the built executable (run by CTest); `test_conan.py` needs network.
- `tests/integration/`: pytest, several anpcx processes at once (run by CTest). `ANPCX_BIN` picks the
  executable.
- `benchmarks/`: `run.py` (orchestration and Conan overhead, saves raw samples) and a `std::chrono`
  program for cold and warm builds against raw CMake.
- `tools/docker/` and `tools/validation/test_matrix.py`: the Linux test matrix.

## Commands

```bash
cmake --workflow --preset debug   # configure, build, test; also asan, tidy, coverage
ctest --preset debug -L unit       # one kind: unit, contract, end_to_end or integration
python3 -m pytest tests/integration
tools/validation/test_matrix.py                    # Linux, in Docker
ANPCX_BIN=out/release/bin/anpcx python3 -m pytest tests -m network   # real Conan
cmake --workflow --preset dist-macos               # standalone binary; also dist-linux, dist-windows
tools/support_table.py out/debug/bin/anpcx         # after changing what a component supports
benchmarks/run.py out/dist/bin/anpcx
cmake --build --preset release --target anpcx_run_benchmarks   # set -DANPCX_BENCHMARK_PROJECT first
```

On macOS use `CXX=/usr/bin/clang++` with `CXXFLAGS` and `LDFLAGS` unset for `asan`.

## Code rules

- Namespace `anpcx`. Style is in the `cpp-code` skill and `.clang-format`.
- Every type and function in a header has a Doxygen block; `/**< */` for unclear fields, `@copydoc` for contract implementations, `@throws` only for real throws.
- Tests are named `GivenXWhenYThenZ`, with `// Given`, `// When`, `// Then` sections; `TEST_P` for tables. Line and function coverage stay at 100% (`coverage` preset).
- Before done: `debug`, `asan` and `tidy` presets and `clang-format --dry-run --Werror` on sources.
- Warnings are errors in every preset. A `NOLINT` needs the check name and a reason.
- Never build a shell command from strings; use `anpcx::Run` with an argument vector.
- Never skip work unless every input that can change its result is in the fingerprint.
- Never delete or `--fresh` a directory the user owns.
- Do not document what is not implemented.
- Do not commit, push or release unless asked.

## Agent skills (rule)

Use the [cpp-skills](https://github.com/andrian-maksym-balaichuk-dev/cpp-skills) set for work in this repository. Claude Code enables it from `.claude/settings.json`; Codex and Copilot users install it from that link. Do not add local copies of its skills.

- Do not guess APIs, flags or results: check, or say you don't know.
- Ask when the answer changes what you build. Ask before subagents or repo-wide work.
- Follow this repository's style and rules first; they win over skill defaults.
- Load only the skill the task needs; none for trivial changes.
