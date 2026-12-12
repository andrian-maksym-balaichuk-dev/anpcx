# Status (2026-12-12)

| Area | State | Notes |
|---|---|---|
| macOS arm64: `debug`, `asan`, `tidy`, coverage, Conan end-to-end | DONE | 174 CTest tests (end-to-end in Python), 100% line and function, 92% branch coverage |
| End-to-end tests in Python (`tests/end_to_end/`) | DONE | written to be portable; never run on Windows |
| Linux arm64 test matrix, 4 distributions x GCC and Clang | DONE | local containers, 174 of 174 each |
| Linux x86-64 | PARTIAL | emulated Debian only, not native, before the latest fixes: 160 of 161. The one failure is the emulator's: it reports a successful `posix_spawnp` for a missing program |
| GitHub Actions | BLOCKED | no remote repository; the workflow has never run |
| Windows | NOT STARTED | `src/system` is POSIX only; needs a Windows machine or CI to validate |
| Standalone macOS binary | DONE | checked with `otool -L`; not tried on a clean or older macOS |
| Multi-process safety of caches | DONE | no kill-during-install or full-disk tests |
| Benchmarks | PARTIAL | fmt only, warm caches, busy desktop; no other package manager besides Conan |
| Competitor research | PARTIAL | `docs/research/`; not all claims verified |
| License audit, notices, SBOM, branding documents | BLOCKED | the write was denied by the permission mode |
| Trademark search | NOT STARTED | the databases could not be queried automatically |
| vcpkg with CMake | PARTIAL | `vcpkg.json` projects only; no `sync`, lock or offline; macOS |
| Meson with Conan or no dependencies | PARTIAL | build, run, test; macOS only so far |
| `--provider`, `--system`, `--generator` | DONE | command line only; no configuration file settings yet |
| Xmake, Make, MSBuild, Bazel | NOT STARTED | detected only |
| `tree`, `why`, `bench`, `optimize`, `toolchain`, `self update`, shell completions | NOT STARTED | |
| Release packaging | NOT STARTED | |

## Release blockers
- `cmake --install` and the Conan package ship no license or third-party notices, although
  nlohmann/json is compiled into the binary.
- No private channel for security reports.

## Known limits
- Conan's skip check reads the default profile file, not profiles it includes. `anpcx sync --refresh` forces a run.
- A Conan default profile that names a different compiler than `CXX` is not detected.
- With Conan dependencies, a preset that sets its own toolchain is rejected; pass the file as `-DCMAKE_TOOLCHAIN_FILE` so both apply.
- A single file is not relinked when a library found only on the linker's default path or `LIBRARY_PATH` changes.
- `anpcx cache clean` waits until programs started by `anpcx run` from the cache exit.
- A changed file inside a Conan package is noticed only if the package manifest changes too.
- A header added earlier on the include path than the one in use is found only when Ninja finds it.
- `anpcx run` on a `--build-dir` configured without anpcx needs one reconfigure to list executables.
- Conan runs from anpcx take turns per Conan home; a `conan` you start yourself is not coordinated.
- Environments replaced by `--refresh` stay on disk until `anpcx cache clean`.
- Tests for `anpcx.toml` projects are thin; `conanfile.py` consumers are not covered.
