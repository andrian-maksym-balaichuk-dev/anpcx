# Agent notes

C++23 CLI that drives CMake, Ninja, ccache and Conan. CMake 3.25+, GoogleTest, nlohmann/json.
Style: [.clang-format](.clang-format), [.clang-tidy](.clang-tidy), [.editorconfig](.editorconfig) and the [cpp-code skill](.claude/skills/cpp-code/SKILL.md).

## Layout

- `include/anpcx/<module>/`: public headers.
- `src/<module>/`: sources. Modules: `core` (no I/O) <- `system` <- `package` <- `build`.
- `apps/anpcx/`: the CLI. Parsing, output and the small commands (`init`, `add`, `cache`, `clean`).
  Move logic into `src/` when a second caller appears.
- `tests/`: `<Unit>Test.cpp` per unit, shared fixtures in `support/`. `tests/end_to_end/`: pytest against
  the built executable (run by CTest); `test_conan.py` needs network.
- `tests/integration/`: pytest, several anpcx processes at once (run by CTest). `ANPCX_BIN` picks the
  executable.
- `benchmarks/`: `run.py` (orchestration and Conan overhead, saves raw samples) and a `std::chrono`
  program for cold and warm builds against raw CMake.
- `docker/` and `scripts/test_matrix.py`: the Linux test matrix.

## Commands

```bash
cmake --workflow --preset debug   # configure, build, test; also asan, tidy, coverage
python3 -m pytest tests/integration
scripts/test_matrix.py                             # Linux, in Docker
ANPCX_BIN=cmake-build-release/apps/anpcx python3 -m pytest -m network   # real Conan
cmake --workflow --preset dist-macos               # standalone macOS binary
benchmarks/run.py cmake-build-dist/apps/anpcx
cmake --build --preset release --target anpcx_run_benchmarks   # set -DANPCX_BENCHMARK_PROJECT first
```

On macOS use `CXX=/usr/bin/clang++` with `CXXFLAGS` and `LDFLAGS` unset for `asan`.

## Code rules

- Namespace `anpcx`. Style is in the `cpp-code` skill and `.clang-format`.
- Warnings are errors in every preset. A `NOLINT` needs the check name and a reason.
- Never build a shell command from strings; use `anpcx::Run` with an argument vector.
- Never skip work unless every input that can change its result is in the fingerprint.
- Never delete or `--fresh` a directory the user owns.
- Do not document what is not implemented.
- Do not commit, push or release unless asked.
