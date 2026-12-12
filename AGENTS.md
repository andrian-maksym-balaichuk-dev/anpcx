# Agent notes

C++23 CLI that drives CMake, Ninja, ccache and Conan. CMake 3.25+, GoogleTest, nlohmann/json.
Style: [.clang-format](.clang-format), [.clang-tidy](.clang-tidy), [.editorconfig](.editorconfig) and the [cpp-code skill](.claude/skills/cpp-code/SKILL.md).

## Layout

- `include/anpcx/<module>/`: public headers.
- `src/<module>/`: sources. Modules: `core` (no I/O) <- `system` <- `package` <- `build`.
- `apps/anpcx/`: the CLI. Parsing, output and the small commands (`init`, `add`, `cache`, `clean`).
  Move logic into `src/` when a second caller appears.
- `tests/`: `<Unit>Test.cpp` per unit, shared fixtures in `support/`, `e2e.sh`, `e2e_conan.sh` (network).
- `benchmarks/`: `std::chrono` program comparing anpcx with raw CMake.

## Commands

```bash
cmake --workflow --preset debug   # configure, build, test; also asan, tidy, coverage
tests/e2e_conan.sh cmake-build-release/apps/anpcx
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
