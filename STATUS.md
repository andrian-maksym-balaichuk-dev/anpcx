# Status (2026-12-12)

Verified on macOS 27 arm64: `debug`, `asan`, `tidy` presets, the `release` build,
`tests/e2e_conan.sh`, and a build and test of fmt 12.1.0.

## Not done
- Linux never run; Windows unsupported.
- vcpkg, other build systems, cross-compilation profiles.
- `tree`, `why`, `bench`, `optimize`, `toolchain`, `self update`.
- Tests for `anpcx.toml` projects; `conanfile.py` consumers are not covered by tests.
- No release automation or packaged binaries.
- No storage limits or garbage collection for `.anpcx/` or the single-file cache (`anpcx cache clean`).
- Research covers only what drove decisions; most competitors are not verified.

## Known limits
- Conan's skip check reads the default profile file, not profiles it includes. `anpcx sync` forces a run.
- A Conan default profile that names a different compiler than `CXX` is not detected.
- A header added earlier on the include path than the one in use is found only when Ninja finds it.
- `anpcx run` on a `--build-dir` configured without anpcx needs one reconfigure to list executables.
