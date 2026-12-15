# Status (2026-12-15)

| Area | State | Notes |
|---|---|---|
| macOS arm64 | DONE | M01 and M02 debug run covered 432 CTest entries. Earlier ASan and tidy runs covered 425 each. Platform and contract skips apply. |
| Coverage | PARTIAL | 89% of lines, 94% of functions, 80% of branches |
| Real Conan and vcpkg | DONE | 31 network tests on macOS arm64, including a private Conan remote and a local vcpkg registry |
| Linux arm64 | DONE | M01 and M02 on Debian with GCC 14 and Clang, 432 CTest entries each. The earlier four-distribution run covered 301 entries each. |
| Linux x86-64 | PARTIAL | passed in CI before the 0.1.0 fixes (run 49110646998); not run since |
| Windows x86-64 and arm64 | PARTIAL | passed in CI with cl, and clang-cl on x86-64, before the 0.1.0 fixes (the same run). The platform code was rewritten since: cross-compiled with MinGW, its unit tests pass under Wine. Finding Visual Studio and ending tools with anpcx have not run on Windows |
| macOS x86-64 | UNVERIFIED | no CI run has finished |
| Release workflow | UNVERIFIED | its tag and platform checks were tried locally; it has never run on GitHub |
| Standalone binaries | PARTIAL | macOS arm64 and Linux arm64 built and started; no clean or older macOS; Windows not built |
| Xcode and Visual Studio generators | UNVERIFIED | tested with a stand-in CMake only |
| Multi-process safety | PARTIAL | concurrent runs and a killed build or install are tested; a full disk is not |
| Benchmarks | PARTIAL | fmt only, warm caches, busy desktop; cold builds not measured since the 0.1.0 fixes |
| vcpkg with CMake | PARTIAL | `anpcx.toml` projects with sync, lock, update and offline; `vcpkg.json` projects with offline reuse of cached assets. Tested on macOS arm64 only |
| Meson with Conan, vcpkg or no dependencies | PARTIAL | build, run, test |
| Component tables, `anpcx <name>`, native vcpkg `--offline` | PARTIAL | real Conan 2.26.2 and vcpkg 2026-11-30 on macOS arm64 only; a local git registry and a local `conan_server` were tried. Ninja strict headers tested with ccache and sccache on managed CMake and Meson builds |
| Shell completions | PARTIAL | bash and zsh loaded on macOS arm64; fish and PowerShell untested |
| Trademark search | NOT STARTED | the databases could not be queried automatically |
| Xmake, Make, Bazel | NOT STARTED | detected only |
| `config`, `vcpkg.json` with Meson, managing Conan profiles | NOT STARTED | |
| `tree`, `why` | PARTIAL | tried on macOS arm64 only. `why --rebuild` names files only with Ninja |
| `bench`, `optimize` | PARTIAL | tried on macOS arm64 only |
| `toolchain` | PARTIAL | real LLVM, CMake and Ninja installs, use, removal and offline reuse on macOS arm64; Linux and Windows not tried |
| `self update`, `rollback` | UNVERIFIED | only against a signed local fixture; there is no release, no signing key, and Windows replacement has not run |

## Release blockers
- The whole CI workflow has to pass on the release commit, above all on Windows.
- `self update`: create a key with `ssh-keygen -t ed25519 -N "" -f anpcx-release`, store the private file as the
  `ANPCX_SIGNING_KEY` secret and the public one as the
  `ANPCX_RELEASE_KEY` repository variable.
- Private vulnerability reporting has to be turned on in the repository's settings; [SECURITY.md](SECURITY.md) relies on it.

## Known limits
- Native Windows verification of toml++ and the vcpkg provider remains deferred.
- On Windows a self-update installs into `anpcx.exe.versions\` and `anpcx.exe` hands over to the activated version,
  one extra process per run after an update. Not yet run on Windows.
- Native Windows runs are pending for Ninja log replacement, cl and clang-cl include tracking, MSVC debug
  information and vcpkg reuse with a pinned Visual Studio installation.
- `anpcx cache clean` removes nothing while a build uses the cache (`--wait` waits); what a running program was
  started from is kept until a later clean.
- Conan package validation uses local file identities and change times. A changed file with an old timestamp can require a package restore.
- CMake lists executables only after a configure that asked for it, so `anpcx run` on a `--build-dir` configured by
  hand needs one such configure first; anpcx does not do it in your directory.
- Conan's cache is not safe for concurrent use. anpcx runs, `anpcx conan …` included, take turns per Conan home;
  a `conan` you start yourself takes no lock, so use `anpcx conan` or give it its own `CONAN_HOME`.
- A replaced environment is removed by a later install once it has been unused for 7 days
  (`ANPCX_ENV_RETENTION_DAYS`); environments of lockfiles no longer used stay until `anpcx cache clean`.
- Native builds follow their backend's header tracking by default. Managed Ninja builds can opt into
  `strict-headers` at the cost of recompiling requested objects.
- A single file is not rebuilt when a header appears that `__has_include` asked for through a macro with another
  name. With `cl`, the compiler's own directories are those in `INCLUDE`.
- Single-file sccache use requires explicit selection and refreshes the cache on a recompile.
- Windows: a `.bat` or `.cmd` tool runs through `cmd.exe`, and an argument with `%`, `"` or a line break, or a line
  over 8191 characters, is refused. Not yet run on Windows.
- Windows: arguments and file names outside the system's code page need Windows 10 1903 or later; before it they are
  not promised. cl, clang-cl and MinGW builds embed the UTF-8 manifest; MinGW also needs a UCRT runtime. Not yet run
  with MinGW.
- The macOS and Windows binaries are not signed.
- A templated Conan profile is reused only when `profile-inputs` says what it reads.
- Compiler checks depend on available macros and Conan profile data. An explicit host profile or custom
  toolchain takes responsibility for ABI compatibility. Version differences within a family produce a warning.
- A `vcpkg.json` preset has to be configured once before `sync`, `--offline` or `--refresh`: only CMake reads what it sets.
- `--offline` with a git registry relies on vcpkg's cache of it; anpcx blocks git's network transports for that run.
