# Changelog

## 0.2.0 (unreleased)
- Added named environments: `[environments.<name>]` in `anpcx.toml` with `compiler`, `provider`, `system`,
  `generator` and `configuration`, chosen with `--env <name>`; `default` applies without it.
- Added `--compiler <spec>` for one command.
- `[providers.*]` keeps TOML's types and nesting, and takes `args` and `env`. vcpkg gained `ports` (features,
  default-features, host, platform), `overrides`, `registries` and `default-registry`; Conan gained `profile-inputs`
  and `conflict-attempts`. Each project with such a table configures once in a new build directory after the upgrade.
- Added `[systems.<name>]`, `[generators.<name>]`, `[caches.<name>]` and `[compilers.<name>]`, with `env`, and
  `args` for build systems.
- Added `anpcx <name> ...` for every component: `anpcx conan remote add`, `anpcx cmake --version`.
- `vcpkg.json` projects take `--offline`, `--frozen` and `--refresh`; `sync` uses the features, triplets and overlays
  the last configure had.
- Changed: `lock` and `update` change only the baseline in your `vcpkg.json`, and keep its formatting.
- Changed: with Conan's default profile, a `CXX` of another compiler family is now an error.
- Changed: a preset's own toolchain file is used together with the provider's instead of being refused.
- Conan profiles with `include()` are reused; templated ones when `profile-inputs` says what they read.
- Added `anpcx completions bash|zsh|fish|powershell` and `--dry-run` for `clean` and `cache clean`.
- Added JSON errors: with `--json` a failure is a document on stdout with a stable `code`, `exitCode`, `message` and
  `suggestion`. `sync`, `lock`, `update`, `clean`, `cache clean` and `version` take `--json`.
- Changed: every `--json` document is an object with `schema`. The lists of `toolchain list`, `optimize` and
  `bench --compare` moved under `toolchains`, `recommendations` and `reports`, and `doctor`'s under `tools`.
- Changed: `--json` on a command that has no document is a usage error instead of being ignored.
- Changed: `cache clean` no longer waits for a program `run` started from the cache; it keeps that one and says so.
- Changed: single files are not compiled through sccache, which cannot be told to check for shadowed headers.
- Fixed: a single file was reused although a header appeared or vanished that it asked about with `__has_include`, or
  one appeared in the compiler's own directories. Cached single files are built once again after the upgrade.
- Fixed: the build in which Ninja compacted its log reported no steps (not on Windows).
- Fixed: a conflict that needed more than seven attempts was reported as unsolvable.
- Fixed: with a toolchain chosen by `toolchain use`, `clean` could remove another environment's build directories.

## 0.1.0 (2026-12-13)
- `anpcx.toml` projects take header-only vcpkg ports that name no target, such as `stb`.
- vcpkg serves single files and Meson projects with dependencies in `anpcx.toml`, through the ports' pkg-config
  files. `ports.<name>.modules` names what a single file links a port by.
- `ports.<name>.targets` names the CMake targets of a port, instead of the first its usage text suggests.
- `--system meson` builds an `anpcx.toml` project from a generated `meson.build`; cross files go in
  `[systems.meson] args`.
- `anpcx run a.cpp b.c ...` builds one program of several sources, compiling only what changed, and
  `--target-triple` compiles it for another target with Clang.
- The Xcode, Visual Studio, NMake and MinGW Makefiles generators are registered; `generator =` takes their ids.
- `why --rebuild` works for Meson projects too.
- `anpcx cache clean` no longer waits for builds: it removes nothing and says so; `--wait` waits.
- Environments replaced by `--refresh` are removed after 7 days (`ANPCX_ENV_RETENTION_DAYS`).
- Windows: `.bat` and `.cmd` tools run through `cmd.exe`; arguments it would change are refused.
- Windows: `self update` installs the release beside the program and activates it, instead of renaming the
  running executable.
- `anpcx install --prefix <dir>` installs CMake and Meson builds.
- A `conanfile.py` that uses `CMakeDeps` gets `MakeDeps` too; before, such a build failed.
- `anpcx.toml` takes several targets (`[target.<name>]`), with private, public and interface settings, and
  `test = true` for `anpcx test`.
- `anpcx init` in a CMake or Meson project adds an `anpcx.toml` beside it, and the project builds as before.
- Changed: `anpcx clean` removes the current environment's build directories; `--all` removes every one.
- Added `[project] mode`, `--mode` and `[package] dependencies`: who describes the build and who the dependencies.
- Changed: a switched compiler, toolchain, provider, generator or mode builds in its own directory, and another
  provider's `anpcx.lock` is kept. Cached Conan environments are prepared once again after the upgrade.
- `anpcx init` takes over sources that have no build files, where they are; `[project]` has `sources` and `include`.
- Added `anpcx tree` and `anpcx why <package>` for Conan and vcpkg dependencies.
- Added `anpcx bench`, `anpcx optimize`, `anpcx toolchain` and `anpcx self`.
- Changed: the configure record keeps one hash per input, so `why --rebuild` can name what changed. Each build
  directory configures once more after the upgrade.
- vcpkg installs the dependencies of `anpcx.toml` projects: `init --provider vcpkg`, `add`, `sync`, `lock`, `update`,
  `--locked` and `--offline`. `vcpkg.json` projects have `sync`, `lock` and `update` too.
- `anpcx.toml` takes the provider, build system, generator and build type, and settings for Conan and vcpkg. It is read
  as full TOML 1.0.
- Changed: `add` and `remove` install what they changed, and write `anpcx.toml` only when that worked; `--no-sync` only edits.
- Fixed: with Conan, `add fmt spdlog` failed on a version conflict. Ranges and versions you left open are now asked for
  again until Conan resolves them; a version you gave is never changed, and the error says which one would fit.
- Fixed: a Conan environment was reused after CMake changed.
- Added `--resolution compatible|newest|exact`, and `resolution` in `[package]`, for Conan and vcpkg.
- Changed: without a default profile anpcx has Conan detect one.
- Windows: builds with cl and clang-cl, finds Visual Studio outside its prompt, and ends its tools when killed.
- Packages include the license, third-party notices and an SBOM; `dist-linux` and `dist-windows` build standalone
  binaries, and `cpack` an archive with its checksum.
- Changed: `sync` in a vcpkg project fails and says why, instead of succeeding without doing anything.
- Fixed: dependencies could be installed for another build type than the one compiled, and a conflicting
  `CMAKE_BUILD_TYPE` or Meson `buildtype` was ignored.
- Fixed: a single file was not rebuilt after a library on a default path or a header earlier on the include path
  changed, and an unreadable dependency list was taken for an empty one.
- Fixed: `cache clean` reported success when files could not be deleted, and left the compiler records.
- Fixed: after anpcx was killed its tools could write into a cache that was being cleaned, and a half-finished
  Conan install could be used.
- Fixed: a directory or a file without execute permission could be taken for a tool.
- Added `anpcx plan` and `anpcx support`.
- Changed: providers, build systems, generators and compiler caches are registered components; the
  planner selects them once and the build follows that plan.
- Fixed: a vcpkg manifest beside a Meson project is reported as ignored instead of dropped silently.
- Fixed: `sync`, `lock` and `update` reject an impossible request before writing anything.
- First working version: see the [support matrix](support-matrix.md).
- Linux: builds and passes the tests with GCC and Clang on Ubuntu, Debian, Fedora and Alpine (arm64).
- macOS: the `dist-macos` preset builds a binary that needs no Homebrew libraries.
- Fixed: `--refresh` rewrote an environment another project's build could be reading.
- Fixed: `cache clean` and `clean` could delete files under a running build.
- Fixed: concurrent runs could start Conan in parallel, or overwrite each other's single-file conanfile.
- Fixed: a damaged environment record ended in an error instead of a reinstall.
- Fixed: single-file debug builds on macOS left a temporary `.dSYM` directory behind each time.
- Fixed: `--target` with `--jobs` failed on Alpine, whose `ninja` is samurai.
- Fixed: compiler cache statistics were missing with ccache older than 4.10.
