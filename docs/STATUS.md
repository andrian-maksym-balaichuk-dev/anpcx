# Status (2026-12-13)

| Area | State | Notes |
|---|---|---|
| macOS arm64: `debug`, `asan`, `tidy` | DONE | 301 CTest tests each, 3 of them skipped as not applicable |
| Coverage | PARTIAL | 93% of lines; the rest is mostly compile-time code, error paths and other systems' code |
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
| Trademark search | NOT STARTED | the databases could not be queried automatically |
| Xmake, Make, Bazel | NOT STARTED | detected only |
| `config`, vcpkg with Meson and single files, vcpkg features and registries in `anpcx.toml`, managing Conan remotes and profiles | NOT STARTED | |
| `tree`, `why` | PARTIAL | tried on macOS arm64 only. `why --rebuild` is CMake only, and names files only with Ninja |
| `bench`, `optimize` | PARTIAL | tried on macOS arm64 only |
| `toolchain` | PARTIAL | a real Ninja install on macOS arm64; an LLVM or CMake download has not been tried, nor Linux or Windows |
| `self update`, `rollback` | UNVERIFIED | only against a signed local fixture; there is no release, no signing key, and Windows replacement has not run |
| Shell completions | NOT STARTED | |

## Release blockers
- The whole CI workflow has to pass on the release commit, above all on Windows.
- `self update`: create a key with `ssh-keygen -t ed25519 -N "" -f anpcx-release`, store the private file as the
  `ANPCX_SIGNING_KEY` secret and the public one as the
  `ANPCX_RELEASE_KEY` repository variable.
- Private vulnerability reporting has to be turned on in the repository's settings; [SECURITY.md](SECURITY.md) relies on it.

## Known limits
- Conan: when requirements clash, anpcx asks again at most 7 times, moving ranges last and then trying older releases of
  packages without a version. A clash that needs more than that is reported.
- `lock` and `update` in a `vcpkg.json` project let vcpkg write that file, which also reformats it.
- toml++ has not been compiled on Linux or Windows yet, nor has the vcpkg provider.
- Conan's skip check reads the default profile file, not profiles it includes. `anpcx sync --refresh` forces a run.
- On Windows a self-update renames the running program aside first; killed between the two renames, the program is only
  in `anpcx.exe.previous`.
- In the one build in which Ninja compacts its log, the steps of that build are not reported.
- The `INCLUDE`, `CL` and `_CL_` directories that single files now watch on Windows have not been tried there.
- A Conan default profile that names a different compiler than `CXX` is not detected.
- With Conan dependencies, a preset that sets its own toolchain is rejected; pass the file as `-DCMAKE_TOOLCHAIN_FILE` so both apply.
- `anpcx cache clean` waits until programs started by `anpcx run` from the cache exit.
- A changed file inside a Conan package is noticed only if the package manifest changes too.
- `anpcx run` on a `--build-dir` configured without anpcx needs one reconfigure to list executables.
- Conan runs from anpcx take turns per Conan home; a `conan` you start yourself is not coordinated.
- Environments replaced by `--refresh` stay on disk until `anpcx cache clean`.
- Tests for `anpcx.toml` projects are thin; `conanfile.py` consumers are not covered.
- A CMake or Meson project is rebuilt when Ninja or Make says so: a new header that is found before the one in use is
  not noticed there. ccache's direct mode has the same limit. Single files are checked for both.
- A single file is not rebuilt when a header appears in one of the compiler's own directories other than
  `/usr/local/include`, or when one that `__has_include` asked for appears.
- With sccache a single file may get an object from before a header was shadowed; its own direct mode is not turned off.
- Windows: batch files are not run as tools, so a `.bat` or `.cmd` wrapper of a compiler or of Conan is refused.
- Windows: arguments and file names outside the system's code page need Windows 10 1903 or later and a build with cl or
  clang-cl, which get the UTF-8 manifest; a MinGW build does not.
- The macOS and Windows binaries are not signed.
