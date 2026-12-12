# anpcx

Less configuring. Less compiling. More C++.

anpcx is a small driver on top of the tools you already use: CMake, Ninja, ccache and Conan.
It does not replace your build system and needs no changes to an existing repository.

> Status: early. macOS is the only platform it has been run on. The name `anpcx` collides with
> other tools and may need to change before any release ([details](docs/research/adoption-strategy.md)).

## What it does for you

```bash
git clone <repo> && cd <repo>
anpcx build            # picks Ninja and ccache when present, runs Conan if there is a conanfile
anpcx build            # nothing changed: no configure, no Conan, just Ninja
anpcx run / anpcx test
```

```bash
anpcx run main.cpp --with fmt --with nlohmann_json   # a single file, nothing written next to it
anpcx init hello && cd hello && anpcx add fmt && anpcx run # a new project
```

anpcx is not faster than a well configured CMake + Ninja + ccache setup. What you get is that setup
without doing it by hand. See [BENCHMARKS.md](BENCHMARKS.md).

## Requirements

- CMake 3.25+ and a C++ compiler
- Optional: Ninja (faster builds, step timings), ccache or sccache, Conan 2 with a default
  profile (`conan profile detect`) for dependencies

## Install from source

```bash
cmake --workflow --preset release          # needs a C++23 compiler
cmake --install cmake-build-release --prefix ~/.local
```

The first configure downloads nlohmann/json (and GoogleTest for test presets) if not installed.

## Commands

| Command | What it does |
|---|---|
| `init [name]` | new project: `anpcx.toml` and `src/main.cpp` |
| `inspect` | describe the project without running any of its code |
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
| vcpkg | detected only; pass its toolchain with `-DCMAKE_TOOLCHAIN_FILE` |
| Meson, Make, MSBuild, Bazel, Xmake, Autotools | detected only |
| Cross-compilation | only through your own toolchain file or preset; untested |
| macOS arm64 | tested |
| Linux | CI configured, never run |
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
- **Lock modes:** `--locked` fails rather than change `anpcx.lock`; `--offline` contacts no Conan
  remote; `--frozen` is both.
- **Trust:** `build`, `run`, `test`, `sync` and `lock` execute code from the project and from Conan
  recipes. There is no sandbox. Only `inspect` is read-only.

## Development

[AGENTS.md](AGENTS.md) · [ARCHITECTURE.md](ARCHITECTURE.md) · [ROADMAP.md](ROADMAP.md) ·
[STATUS.md](STATUS.md) · [CONTRIBUTING.md](CONTRIBUTING.md) · [SECURITY.md](SECURITY.md) · MIT
