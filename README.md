# anpcx

Less configuring. Less compiling. More C++.

anpcx is a small driver on top of the tools you already use: CMake, Meson, Ninja, ccache, Conan and vcpkg.
It does not replace your build system and needs no changes to an existing repository.

> Status: early, unreleased. Tested on macOS arm64 and in Linux arm64 containers; no Windows support.
> The name `anpcx` has had no trademark search yet.

## What it does for you

```bash
git clone <repo> && cd <repo>
anpcx build            # picks Ninja and ccache when present, runs Conan if there is a conanfile
anpcx build            # nothing changed: no configure, no Conan, just Ninja
anpcx run / anpcx test
```

```bash
anpcx build --provider conan --system cmake --generator Ninja
anpcx build --provider vcpkg --system cmake            # needs a vcpkg.json and VCPKG_ROOT
anpcx build --provider conan --system meson
```

```bash
anpcx run main.cpp --with fmt --with nlohmann_json   # a single file, nothing written next to it
anpcx init hello && cd hello && anpcx add fmt && anpcx run # a new project
```

anpcx does not compile faster than a well configured CMake + Ninja + ccache setup. What you get is
that setup without doing it by hand, and no Conan run when dependencies are unchanged: about 4 ms
against 260 ms for `conan install` with fmt on one Mac. See [BENCHMARKS.md](BENCHMARKS.md).

## Requirements

- CMake 3.25+ and a C++ compiler; Meson and Ninja for `meson.build` projects
- Optional: vcpkg, found through `VCPKG_ROOT` or `PATH`
- Optional: Ninja (faster builds, step timings), ccache or sccache, Conan 2 with a default
  profile (`conan profile detect`) for dependencies

## Install from source

```bash
cmake --workflow --preset release          # needs a C++23 compiler (tests also need Python and pytest)
cmake --install out/release --prefix ~/.local
```

On macOS, `cmake --workflow --preset dist-macos` builds with Apple Clang a binary that runs on
macOS 13.3 or later without Homebrew libraries (in `out/dist/`).

The first configure downloads nlohmann/json (and GoogleTest for test presets) if not installed.

## Commands

| Command | What it does |
|---|---|
| `init [name]` | new project: `anpcx.toml` and `src/main.cpp` |
| `inspect` | describe the project without running any of its code |
| `plan` | show what `build` would use, without building |
| `support` | list providers, build systems, generators, caches and compilers |
| `add` / `remove` | edit dependencies in `anpcx.toml` |
| `sync`, `lock`, `update` | install, lock (keeping versions), re-resolve |
| `build`, `run`, `test`, `clean` | the usual |
| `run file.cpp [--with pkg] [-- args]` | single file |
| `profile build` | time per phase, slowest steps, cache hits, peak memory |
| `cache stats` / `cache clean`, `doctor`, `env` | housekeeping |

`tree`, `why`, `bench`, `optimize`, `toolchain` and `self update` are not implemented and say so.
`anpcx --help` lists the options.

## Support matrix

| Area | State |
|---|---|
| CMake projects (incl. nested, presets, own build directory) | yes |
| `anpcx.toml` projects, single C and C++ files | yes (executables only, no tests yet) |
| Conan 2 (`conanfile.txt`, `conanfile.py`, `anpcx.toml`) | yes; `conanfile.py` not covered by tests |
| vcpkg (`vcpkg.json`) | with CMake only; installs while configuring, so no `sync`, `lock` or `update` |
| Meson (`meson.build`) | with Conan or no dependencies; build, run, test |
| Make, MSBuild, Bazel, Xmake, Autotools | detected only |
| Cross-compilation | only through your own toolchain file or preset; untested |
| macOS arm64 | tested |
| Linux arm64 (Ubuntu 24.04, Debian 13, Fedora 42, Alpine 3.22) | tested in containers; needs GCC 14+ or Clang 19+ to build |
| Linux x86-64 | not tested |
| Windows | not supported |

## How it behaves

- **Files it writes:** `.anpcx/` in the project (ignored by Git on its own), or the user cache for a
  read-only tree. `anpcx.toml` projects also get `anpcx.lock`. An existing project gets `anpcx.lock` only
  when you run `anpcx lock` or `anpcx update`. `add` and `remove` edit `anpcx.toml`.
- **When it configures:** first build, or when something anpcx controls changed (arguments, `CC`,
  `CXXFLAGS` and similar, compiler or CMake binary, toolchain, preset files). Edits to
  `CMakeLists.txt` are picked up by the generated build itself. Because CMake ignores a new
  compiler or flags in an old cache, anpcx reconfigures its own directory with `--fresh`.
- **`--build-dir`:** your directory is built as it is and never wiped.
- **Choosing tools:** without flags, `CMakeLists.txt` wins over `meson.build` and a conanfile over
  `vcpkg.json`. A vcpkg toolchain you pass yourself, by `-D`, environment or preset, is left as it is.
  A manifest that cannot be used (vcpkg missing, or vcpkg with Meson) is an error; `--provider none`
  leaves dependencies to the build, and then `--offline`, `--locked` and `--refresh` are refused, as they
  are for a `--build-dir` anpcx did not configure.
- **Presets:** `inherits` and `include` are followed, source, preset name and environment macros are expanded; build presets are not read. When the build type of a
  preset cannot be read or has no provider equivalent, pass `--debug` or `--release`.
- **Lock modes:** `--locked` fails rather than change `anpcx.lock`; `--offline` contacts no Conan
  remote; `--frozen` is both.
- **Trust:** `build`, `run`, `test`, `sync` and `lock` execute code from the project and from Conan
  recipes. There is no sandbox. Only `inspect` is read-only.

## Development

[AGENTS.md](AGENTS.md) · [ARCHITECTURE.md](ARCHITECTURE.md) · [ROADMAP.md](ROADMAP.md) ·
[STATUS.md](STATUS.md) · [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · MIT
