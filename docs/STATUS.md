# Status (2026-12-14)

| Area | State | Notes |
|---|---|---|
| macOS arm64: `debug`, `asan`, `tidy` | DONE | 425 CTest tests each, some skipped as not applicable |
| Coverage | PARTIAL | 89% of lines, 94% of functions, 80% of branches |
| Real Conan and vcpkg | DONE | 9 tests on macOS arm64 |
| Linux arm64, 4 distributions x GCC and Clang | DONE | local containers, release builds, 301 tests each |
| Linux x86-64 | PARTIAL | passed in CI before the 0.1.0 fixes (run 49110646998); not run since |
| Windows x86-64 and arm64 | PARTIAL | passed in CI with cl, and clang-cl on x86-64, before the 0.1.0 fixes (the same run). The platform code was rewritten since: cross-compiled with MinGW, its unit tests pass under Wine. Finding Visual Studio and ending tools with anpcx have not run on Windows |
| macOS x86-64 | UNVERIFIED | no CI run has finished |
| Release workflow | UNVERIFIED | its tag and platform checks were tried locally; it has never run on GitHub |
| Standalone binaries | PARTIAL | macOS arm64 and Linux arm64 built and started; no clean or older macOS; Windows not built |
| Xcode and Visual Studio generators | UNVERIFIED | tested with a stand-in CMake only |
| Multi-process safety | PARTIAL | concurrent runs and a killed build or install are tested; a full disk is not |
| Benchmarks | PARTIAL | fmt only, warm caches, busy desktop; cold builds not measured since the 0.1.0 fixes |
| vcpkg with CMake | PARTIAL | `anpcx.toml` projects with sync, lock, update and offline; `vcpkg.json` projects without offline. Tested on macOS arm64 only |
| Meson with Conan or no dependencies | PARTIAL | build, run, test |
| Component tables, `anpcx <name>`, native vcpkg `--offline` | PARTIAL | real Conan 2.26.2 and vcpkg 2026-11-30 on macOS arm64 only; a local git registry and a local `conan_server` were tried. Generator, cache and compiler tables with stand-in tools only |
| Shell completions | PARTIAL | bash and zsh loaded on macOS arm64; fish and PowerShell untested |
| Trademark search | NOT STARTED | the databases could not be queried automatically |
| Xmake, Make, Bazel | NOT STARTED | detected only |
| `config`, vcpkg with Meson and single files, managing Conan profiles | NOT STARTED | |
| `tree`, `why` | PARTIAL | tried on macOS arm64 only. `why --rebuild` is CMake only, and names files only with Ninja |
| `bench`, `optimize` | PARTIAL | tried on macOS arm64 only |
| `toolchain` | PARTIAL | a real Ninja install on macOS arm64; an LLVM or CMake download has not been tried, nor Linux or Windows |
| `self update`, `rollback` | UNVERIFIED | only against a signed local fixture; there is no release, no signing key, and Windows replacement has not run |

## Release blockers
- The whole CI workflow has to pass on the release commit, above all on Windows.
- `self update`: create a key with `ssh-keygen -t ed25519 -N "" -f anpcx-release`, store the private file as the
  `ANPCX_SIGNING_KEY` secret and the public one as the
  `ANPCX_RELEASE_KEY` repository variable.
- Private vulnerability reporting has to be turned on in the repository's settings; [SECURITY.md](SECURITY.md) relies on it.

## Known limits
- toml++ has not been compiled on Linux or Windows yet, nor has the vcpkg provider.
- On Windows a self-update renames the running program aside first; killed between the two renames, the program is only
  in `anpcx.exe.previous`.
- On Windows, the build in which Ninja compacts its log reports no steps.
- The `INCLUDE`, `CL` and `_CL_` directories that single files now watch on Windows have not been tried there.
- `anpcx cache clean` waits for builds in progress; what a running program was started from is kept.
- A changed file inside a Conan package is noticed only if the package manifest changes too.
- CMake lists executables only after a configure that asked for it, so `anpcx run` on a `--build-dir` configured by
  hand needs one such configure first; anpcx does not do it in your directory.
- Conan runs from anpcx take turns per Conan home; a `conan` you start yourself is not coordinated.
- Environments replaced by `--refresh` stay on disk until `anpcx cache clean`.
- Tests for `anpcx.toml` projects are thin; `conanfile.py` consumers are not covered.
- A CMake or Meson project is rebuilt when Ninja or Make says so: a new header that is found before the one in use is
  not noticed there. ccache's direct mode has the same limit. Single files are checked for both.
- A single file is not rebuilt when a header appears that `__has_include` asked for through a macro with another
  name. With `cl`, the compiler's own directories are those in `INCLUDE`.
- Single files are not cached by sccache.
- Windows: batch files are not run as tools, so a `.bat` or `.cmd` wrapper of a compiler or of Conan is refused.
- Windows: arguments and file names outside the system's code page need Windows 10 1903 or later and a build with cl or
  clang-cl, which get the UTF-8 manifest; a MinGW build does not.
- The macOS and Windows binaries are not signed.
- A templated Conan profile is reused only when `profile-inputs` says what it reads.
- Conan's default profile is compared with the compiler by family; libstdc++ against libc++ and MSVC's runtime are not.
- A `vcpkg.json` preset has to be configured once before `sync`, `--offline` or `--refresh`: only CMake reads what it sets.
- `--offline` with a git registry relies on vcpkg's cache of it; anpcx blocks git's network transports for that run.
