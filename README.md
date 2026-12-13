# anpcx

Less configuring. Less compiling. More C++.

anpcx is a small driver on top of the tools you already use: CMake, Meson, Ninja, ccache, Conan and vcpkg.
It does not replace your build system and needs no changes to an existing repository.

> Status: early, unreleased. Developed on macOS arm64 and tested in Linux containers; Windows support is new.
> [STATUS.md](docs/STATUS.md) lists what was tested where.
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
anpcx build --provider vcpkg --system cmake            # needs VCPKG_ROOT
anpcx build --provider conan --system meson
```

```bash
anpcx run main.cpp --with fmt --with nlohmann_json   # a single file, nothing written next to it
anpcx init hello --provider vcpkg && cd hello              # a new project; --provider conan works the same
anpcx add fmt && anpcx run                                 # installs, locks, builds
```

anpcx does not compile faster than a well configured CMake + Ninja + ccache setup. What you get is
that setup without doing it by hand, and no Conan run when dependencies are unchanged: about 4 ms
against 230 ms for `conan install` with fmt on one Mac. See [BENCHMARKS.md](docs/performance/BENCHMARKS.md).

## Requirements

- CMake 3.25+ and a C++ compiler; Meson and Ninja for `meson.build` projects
- Optional: vcpkg, found through `VCPKG_ROOT` or `PATH`
- Optional: Ninja (faster builds, step timings), ccache or sccache, Conan 2 for dependencies; without a default
  profile anpcx has Conan detect one

## Install from source

```bash
cmake --workflow --preset release          # needs a C++23 compiler (tests also need Python and pytest)
cmake --install out/release --prefix ~/.local
```

The presets `dist-macos`, `dist-linux` and `dist-windows` build into `out/dist/` a binary that needs nothing installed:
on macOS 13.3 or later, on any Linux distribution, and without the Visual C++ runtime. `cpack` in that directory
makes an archive with its SHA-256.

The first configure downloads nlohmann/json and toml++ (and GoogleTest for test presets) if not installed.

## Commands

| Command | What it does |
|---|---|
| `init [name] [--provider id]` | `anpcx.toml` beside existing CMake or Meson files or for loose sources, or a new project with `src/main.cpp` |
| `inspect` | describe the project without running any of its code |
| `plan` | show what `build` would use, without building |
| `support` | list providers, build systems, generators, caches and compilers |
| `add` / `remove` | edit dependencies in `anpcx.toml` and install them; `--no-sync` only edits |
| `sync`, `lock`, `update` | install, lock (keeping versions), re-resolve |
| `build`, `run`, `test`, `clean` | the usual |
| `run file.cpp [--with pkg] [-- args]` | single file |
| `tree [--depth n] [--invert] [--package name] [--json]` | the dependency graph the provider resolved |
| `why <package>` | what requires a package |
| `why [--rebuild\|--provider\|--system\|--generator\|--compiler\|--configuration\|--cache] [--json]` | what was chosen and why; `--rebuild` prepares dependencies but configures and compiles nothing |
| `bench build\|sync\|run [file]\|startup` | median, mean, deviation and p95; `--scenario noop\|clean\|configure\|incremental`, `--compare gcc,clang` or `ninja,makefiles`, `--save`, `--baseline` |
| `optimize [--build] [--dependencies\|--memory]` | suggestions; only `--apply <id>` writes, one key of `[build]` |
| `toolchain list\|current\|info\|use\|pin` | choose a compiler per project (`.anpcx-toolchain`) or `--global`; `CC` and `CXX` win |
| `toolchain install\|remove\|update` | LLVM, Ninja and CMake from their GitHub releases, checked against the published SHA-256 |
| `self version\|update\|rollback` | `update` needs a build with a release key; releases are not published yet |
| `profile build` | time per phase, slowest steps, cache hits, peak memory |
| `cache stats` / `cache clean`, `doctor`, `env` | housekeeping |

With vcpkg, `tree` and `why` install first, because vcpkg reports only what it installed.

Managed tools live in `~/.local/share/anpcx` (`ANPCX_DATA_DIR` overrides it).
`anpcx --help` lists the options.

## anpcx.toml

```toml
[project]
name = "app"
standard = 23
sources = ["src"]           # optional: files and directories (searched with their subdirectories)
include = ["include"]       # optional: include directories

[package]
provider = "vcpkg"          # or "conan", the default

[dependencies]
fmt = "*"                   # vcpkg also takes "11.0.2" and ">=11.0.2"; Conan takes its own ranges

[build]                     # all optional
system = "cmake"
generator = "ninja"
configuration = "release"
jobs = 8
cache = true

[providers.vcpkg]           # all optional
triplet = "x64-linux"
host-triplet = "x64-linux"
overlay-ports = ["ports"]
overlay-triplets = ["triplets"]

[providers.conan]           # all optional
profile-host = "default"    # a name, or a file of the project
profile-build = "default"
build-policy = "missing"
remotes = ["conancenter"]   # ones that `conan remote add` made known
settings."compiler.cppstd" = 23
options."spdlog/*:header_only" = true
conf."tools.build:jobs" = 4
```

The command line and `CMAKE_GENERATOR` win over `[build]` and `[package]`. The file may also stand beside a
`CMakeLists.txt` or `meson.build`; that project's own manifest then still lists the dependencies. Unknown settings are
errors. Do not write passwords in it: log in with `conan remote login`.

`anpcx init` in a directory of sources without build files moves nothing: it lists them in `sources` and the
directories their `#include` lines need in `include`. It leaves out hidden, build, test, example and third-party
directories, and stops when two files define `main()`. Dependencies are not detected. Files added later outside
a listed directory need to be added to `sources`.

## Targets and project modes

```toml
[project]
name = "calc"
mode = "native"                  # build from this file although CMakeLists.txt is there; "legacy" is the other way

[package]
dependencies = "anpcx"           # [dependencies] here, or "provider" for conanfile and vcpkg.json

[target.math]
type = "static"                  # executable, static, shared, object, interface
sources = ["lib"]
public-include = ["include"]     # unprefixed or private-: this target; public-: also its users; interface-: only they
public-defines = ["MATH=1"]
aliases = ["calc::math"]

[target.calc]
sources = ["app/main.cpp"]
link = ["calc::math", "fmt", "system:m"]
compile-options = ["-Wall"]      # also link-options

[dependencies]
fmt = "*"
```

Without `mode`, a project with its own build files is built from them; `--mode legacy|native` overrides it for one
command. The environment a build was first made in uses `.anpcx/build/<type>`; another compiler, toolchain,
provider, its settings, generator or mode gets directories of its own, dependencies included. A second provider
locks into `anpcx.<provider>.lock`. `anpcx clean` removes the build directories of the environment a build would
use now, and `clean --all` every one; a `--build-dir` is never removed.

`test = true` on an executable target makes `anpcx test` run it.

## Environments

```toml
[environments.default]      # used when --env is not given
configuration = "release"

[environments.gcc]
compiler = "gcc@15"         # as `toolchain use` takes it
configuration = "debug"
provider = "vcpkg"          # also: system, generator
```

`anpcx build --env gcc` lays these over the rest of `anpcx.toml`; command-line options beat both. A compiler named
with `--env` or `--compiler` beats `CC` and `CXX`; the one of `default` does not. Each different setup builds in
its own directory, so going back to one reuses it, and `clean --env gcc` removes only that one. `add` and `remove`
change the one list of dependencies that all environments share.

## Support

| Area | State |
|---|---|
| CMake projects (incl. nested, presets, own build directory) | yes |
| `anpcx.toml` projects | yes: executables and libraries, tests of executables |
| Single C and C++ files | yes |
| Conan 2 (`conanfile.txt`, `conanfile.py`, `anpcx.toml`) | yes; `conanfile.py` is not covered by tests |
| vcpkg (`vcpkg.json`, `anpcx.toml`) | with CMake only; `vcpkg.json` projects have no `--offline` or `--refresh` |
| Meson (`meson.build`) | with Conan or no dependencies; build, run, test |
| Make, Bazel, Xmake, Autotools, GN | detected only |
| macOS, Linux, Windows | yes, on arm64 and x86-64; Windows with fewer guarantees |

[The support matrix](docs/support-matrix.md) has every component and its limits.

## How it behaves

- **Files it writes:** `.anpcx/` in the project (ignored by Git on its own), or the user cache for a
  read-only tree. `anpcx.toml` projects also get `anpcx.lock`. An existing project gets `anpcx.lock` only
  when you run `anpcx lock` or `anpcx update`. `add` and `remove` write `anpcx.toml` only after the
  installation succeeded.
- **When it configures:** first build, or when something anpcx controls changed (arguments, `CC`,
  `CXXFLAGS` and similar, compiler or CMake binary, toolchain, preset files). Edits to
  `CMakeLists.txt` are picked up by the generated build itself. Because CMake ignores a new
  compiler or flags in an old cache, anpcx reconfigures its own directory with `--fresh`.
- **`--build-dir`:** your directory is built as it is and never wiped.
- **Windows:** when no compiler is on `PATH`, anpcx finds Visual Studio and the Windows SDK itself, so it works
  outside a developer prompt. Batch files are never run as tools.
- **Choosing tools:** without flags, `CMakeLists.txt` wins over `meson.build` and a conanfile over
  `vcpkg.json`. A vcpkg toolchain you pass yourself, by `-D`, environment or preset, is left as it is.
  A manifest that cannot be used (vcpkg missing, or vcpkg with Meson) is an error; `--provider none`
  leaves dependencies to the build, and then `--offline`, `--locked` and `--refresh` are refused, as they
  are for a `--build-dir` anpcx did not configure.
- **Presets:** `inherits` and `include` are followed, source, preset name and environment macros are expanded; build presets are not read. When the build type of a
  preset cannot be read or has no provider equivalent, pass `--debug` or `--release`.
- **Resolution:** `--resolution`, or `resolution` in `[package]`, says how far anpcx may go to make dependencies fit.
  `compatible` (default) may take an older release of a package that has no version. `newest` never does, and reports
  the clash. `exact` requires an exact version for every dependency. vcpkg takes versions from one baseline and has no
  such clash, so there `compatible` and `newest` behave alike. A version you give is never changed, and each package
  can have its own: `anpcx add fmt@11.0.2`.
- **Lock modes:** `--locked` fails rather than change `anpcx.lock`; `--offline` contacts no Conan
  remote, and takes vcpkg packages from the local binary cache only; `--frozen` is both.
- **vcpkg versions:** vcpkg has no lockfile. For `anpcx.toml`, `anpcx.lock` holds the baseline, which fixes every port;
  `update` moves it to the commit your vcpkg checkout is at, so `git pull` there first. A `vcpkg.json` project is pinned
  by the baseline in its own files: `lock` adds a missing one and `update` moves it, both through vcpkg itself.
- **Trust:** `build`, `run`, `test`, `sync` and `lock` execute code from the project and from Conan
  recipes. There is no sandbox. Only `inspect` is read-only.

## Development

[AGENTS.md](AGENTS.md) · [ARCHITECTURE.md](docs/ARCHITECTURE.md) · [ROADMAP.md](docs/ROADMAP.md) ·
[STATUS.md](docs/STATUS.md) · [CONTRIBUTING.md](docs/CONTRIBUTING.md) · [SECURITY.md](docs/SECURITY.md) · MIT
