![anpcx — build tooling](cover.svg)

**One command to build a C++ project with the tools it already uses.** anpcx drives CMake or Meson, picks up Ninja and ccache, and handles dependencies through Conan or vcpkg.

[Install](#install-from-source) · [Commands](#commands) · [Supported configurations](#support) · [Benchmarks](docs/performance/BENCHMARKS.md)

### What happens on the second build?

If the recorded inputs match, anpcx can skip configuration and call Ninja directly. In [200 interleaved runs on an Apple M4](docs/performance/BENCHMARKS.md), that change reduced no-op time for an `anpcx.toml` project from **13.36 ms to 5.53 ms**. Plain CMake moved from 5.18 ms to 5.47 ms, a small regression.

> Status: early, unreleased. Developed on macOS arm64 and tested in Linux containers; Windows support is new.
> [STATUS.md](docs/STATUS.md) lists what was tested where.
> The name `anpcx` has had no trademark search yet.

## What it does for you

```bash
# Inside an existing C++ project
anpcx build            # picks Ninja and ccache when present, runs Conan if there is a conanfile
anpcx build            # nothing changed: no configure, no Conan, just Ninja
anpcx run\nanpcx test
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

- CMake 3.25+ and a C++ compiler; Meson and Ninja for `meson.build` projects; make for a `Makefile`, Ninja for a `build.ninja`, qmake and make for a `*.pro`, make (and autoconf for a checkout) for a `configure.ac`, Xmake for an `xmake.lua`, msbuild for a `.sln` or `.vcxproj`, xcodebuild for an `.xcodeproj`, buck2 for a `.buckconfig`, gn and Ninja for a `.gn`, bazel or bazelisk for a `MODULE.bazel`, premake5 and make for a `premake5.lua`, scons for an `SConstruct`
- Windows 10 1903 or later for names and arguments outside the system's code page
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
| `support` | list providers, build systems, generators, caches, compilers and tools |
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
| `cache stats` / `cache clean`, `doctor`, `env` | housekeeping; `clean` and `cache clean` take `--dry-run`. While builds use the cache, `cache clean` removes nothing and says so; `--wait` waits for them |
| `completions bash\|zsh\|fish\|powershell` | a completion script, e.g. `eval "$(anpcx completions bash)"`; fish and PowerShell are untested |
| `<name> ...` | the tool of that component, everything after its name as written, with the `env` of its table in `anpcx.toml`: `anpcx conan remote login`, `anpcx vcpkg search fmt`, `anpcx cmake --version`. Other popular tools (`make`, `bazel`, `xmake`, `pkg-config`, `clang-tidy`, `gdb` and more) run the same way when installed; anpcx does nothing else with them. `anpcx --help` lists the names |

With vcpkg, `tree` and `why` install first, because vcpkg reports only what it installed.

Managed tools live in `~/.local/share/anpcx` (`ANPCX_DATA_DIR` overrides it).
`anpcx --help` lists the options. Use `--compiler-cache NAME` to select an installed cache or
`--no-cache` to disable automatic selection. `anpcx cache stats --json` reports counters by tool.
For single files, select sccache explicitly. When a file needs recompiling, anpcx asks sccache for a fresh result.

## Scripts and CI

With `--json` a command prints one document on stdout and nothing else there; tools write to stderr. Every document
has `schema`, which changes when a key is removed or changes meaning. A failure is a document too:

```json
{"schema": 1, "error": {"code": "no-project", "kind": "environment", "exitCode": 3,
                        "message": "no project here: ...", "suggestion": ["anpcx", "init"]}}
```

```bash
anpcx sync --locked --json                      # fails instead of changing anpcx.lock
anpcx build --locked --release --json > build.json || jq -r .error.code build.json
```

anpcx never prompts. Exit codes are listed in `anpcx --help`.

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
# overlay-inputs = ["pin.txt", "env:SDK_VERSION"]   # all inputs outside the overlays, or [] if none
ports.fmt = { features = [], default-features = false }   # also host, platform
# ports.libpng.modules = ["libpng16"]   # single files: the pkg-config modules to link, instead of all of them
# ports.fmt.targets = ["fmt::fmt-header-only"]   # CMake: instead of the first the port suggests
overrides = [{ name = "zlib", version = "1.3.1" }]
default-registry = { kind = "git", repository = "https://example.com/registry", baseline = "<commit>" }
registries = []             # as in vcpkg-configuration.json
args = ["--clean-after-build"]
env = { VCPKG_MAX_CONCURRENCY = "4" }

[providers.pkg-config]       # all optional; modules come from [dependencies]: "*", "1.2" or ">=1.2"
path = ["pc"]               # more directories of .pc files, in front of PKG_CONFIG_PATH
static = false              # --static

[providers.conan]           # all optional
profile-host = "default"    # a name, or a file of the project
profile-build = "default"
build-policy = "missing"
remotes = ["conancenter"]   # ones that `conan remote add` made known
settings."compiler.cppstd" = 23
options."spdlog/*:header_only" = true
conf."tools.build:jobs" = 4
args = ["--envs-generation=false"]
env = { CONAN_LOG_LEVEL = "status" }
profile-inputs = ["env:CI"]  # what a templated profile reads; without it such a profile is never reused
conflict-attempts = 64       # how often to ask Conan again when requirements clash

[systems.cmake]             # build systems, generators, caches, compilers and tools have tables too
args = ["--warn-uninitialized"]   # build systems only: added to the configure step
env = { CMAKE_EXPORT_COMPILE_COMMANDS = "ON" }

[generators.ninja]          # use generators.ninja-multi for Ninja Multi-Config
strict-headers = true       # recheck shadowed headers on each managed build

[compilers.clang]           # used when the build compiles with it
env = { CCC_OVERRIDE_OPTIONS = "" }
```

Component tables use `[providers.<name>]`, `[systems.<name>]`, `[generators.<name>]`, `[caches.<name>]`,
`[compilers.<name>]` and `[tools.<name>]`. Use the names from `anpcx --help`. Single-file metadata can also set tool environments.
An `env` entry accepts a string, a single-line file such as `VALUE = { file = "setting.txt" }` relative to the
manifest, or a reference such as `VALUE = { from-env = "INPUT" }`. An unset variable gives an empty string.
Providers and build systems that declare `args` accept native arguments. Use `anpcx <name> ...` to run a tool directly.
`clang-tidy`, `clangd` and `cppcheck` are given the compile database of the last CMake or Meson build, unless
you name one (or, for `cppcheck`, files). A CMake build directory configured before this has none until it is
configured afresh. `anpcx lldb` and `anpcx gdb` without a program build and open the one `run` would start;
`anpcx doxygen` without a file runs in the project root.
`distcc` compiles only when named, with `--compiler-cache distcc`; which hosts it uses is its own setting.
`icecc` compiles only when named too, with `--compiler-cache icecc`; BuildCache is chosen like ccache and sccache.

If a newly created header can hide one later in the include path, enable `strict-headers` in the selected Ninja
table. On managed CMake and Meson builds this clears Ninja’s dependency log before building, so requested
objects with compiler dependencies rebuild each time. It disables ccache direct mode and forces sccache to
refresh. External build directories reject this setting. The default keeps Ninja’s normal incremental behavior.

For vcpkg, declare `overlay-inputs` only when the list is complete. Omit it to run vcpkg on each overlay build.
If a baseline update changes both native JSON files, the next anpcx operation can recover an interrupted pair.
Other programs can see the interval between the two file replacements.

The command line and `CMAKE_GENERATOR` win over `[build]` and `[package]`. The file may also stand beside a
`CMakeLists.txt` or `meson.build`; that project's own manifest then still lists the dependencies. Unknown settings are
errors. `args` and `env` work the same for every provider. anpcx checks only the keys and what it must decide itself; Conan
and vcpkg judge the values. Do not write passwords in it: log in with `anpcx conan remote login`. An argument that would undo `--locked`,
`--offline` or the choice of triplet is refused. `args` also reach a `vcpkg.json` project; `env`, `ports`,
`overrides` and registries are for `anpcx.toml` dependencies.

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
| Single files, and programs of several sources (`anpcx run main.cpp a.c`) | yes |
| Conan 2 (`conanfile.txt`, `conanfile.py`, `anpcx.toml`) | yes; a `conanfile.py` is run on every build |
| pkg-config (`--provider pkg-config`, modules under `[dependencies]`) | installed libraries for Make, Ninja build files, qmake, Autotools, Xmake and single files; installs nothing, looked up on every build |
| conda (`--provider conda`, `[dependencies]` of `anpcx.toml`) | micromamba, mamba or conda installs from `channels` (conda-forge) into anpcx's directory; CMake finds them, other systems get pkg-config flags; no lockfile |
| pixi (`pixi.toml`) | `pixi install`; CMake finds the default environment, other systems get pkg-config flags |
| xrepo (`--provider xrepo`, `[dependencies]`) | compiler flags from `xrepo fetch`; not CMake |
| Spack, Nix (`--provider spack\|nix`, `[dependencies]`) | installed prefixes for CMake or pkg-config; Nix versions come from the flake (`flake` setting, `nixpkgs`) |
| vcpkg (`vcpkg.json`, `anpcx.toml`) | `vcpkg.json` with CMake; `anpcx.toml` dependencies also with Meson and single files |
| Meson (`meson.build`, or `anpcx.toml` with `--system meson`) | with Conan, vcpkg or no dependencies; build, run, test, install |
| Make (`Makefile`, `GNUmakefile`) | build, `run --target <file>`, `test` (the `check` or `test` target), with Conan or vcpkg flags in `CPPFLAGS` and `LDLIBS`; no build type, no `--build-dir` |
| Ninja (a hand-written `build.ninja`, `--system ninja-build`) | like Make, with Ninja's step timings; `test` runs the `check` or `test` target; no `-D` |
| SCons (`SConstruct`) | build, `run`, `test` (a `check` or `test` alias), `-D` as ARGUMENTS; no provider flags, build type or `--build-dir`; Linux and macOS |
| Premake (`premake5.lua`) | `premake5 gmake` then make, where the script says (in the sources by default); `run`, Debug and Release, `-D` as script options, with provider flags; no `test`; Linux and macOS |
| Bazel (`MODULE.bazel`) | `bazel build //...` or `--target`, `run`, `test`, Debug and Release, `-D` as `--define`, no provider flags (Bazel refuses include paths outside its own tree); `--offline` is `--nofetch`; Linux and macOS |
| GN (`.gn`) | `gn gen` and ninja outside the sources, `run`, `-D` as GN arguments, `--build-dir`; no provider flags, build type or `test`; Linux and macOS |
| MSBuild (`*.sln`, `*.vcxproj`) | `msbuild` into a directory of anpcx, `run`, `-D` as properties, `-t` for `--target`, Debug and Release, with provider flags through `CL` and `_LINK_`; no `test`, compiler cache or `--preset`; written for Windows, not yet run there |
| Xcode (`*.xcworkspace`, `*.xcodeproj`) | `xcodebuild` into a directory of anpcx, `run`, `-D` as build settings, `--target` as target or scheme, Debug and Release, with provider flags as `OTHER_*FLAGS`; no `test`, compiler cache or `--preset`; macOS, needs Xcode |
| Buck2 (`.buckconfig`, `BUCK`) | `buck2 build` of one target into a directory of anpcx, `run`, `test`, `-D` as `-c` overrides, with provider flags as `cxx.cppflags` and `cxx.ldflags`; needs a project that brings its prelude and toolchains; not yet run against the real buck2 |
| Xmake (`xmake.lua`) | build, `run`, `test` (`add_tests`), Debug and Release, `-D` as project options, `--build-dir`, with provider flags; configuration is kept apart from your own `.xmake`; Linux and macOS |
| Autotools (`configure.ac`) | `autoreconf -i` when there is no `configure` (writes into the sources), then configure and make outside them; `run`, `test` (`make check`), Debug and Release, `-D` as configure arguments, `--build-dir`, with provider flags; Linux and macOS |
| qmake (`*.pro`) | build, `run`, `test` (`make check` of a `testcase` project), Debug and Release, `-D` as qmake assignments, `--build-dir`, with provider flags; built outside the sources; Linux and macOS |
| Bazel, Xmake, Autotools, GN | detected only |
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
- **Compiler and Conan:** without `profile-host`, a compiler of another family than the one Conan's default profile
  names is an error, because the packages would have another ABI. Another major version is only noted.
- **Choosing tools:** without flags, `CMakeLists.txt` wins over `meson.build`, then `xmake.lua`, `configure.ac`, a
  Makefile, `build.ninja` and a `.pro` file, and a conanfile over `vcpkg.json`. An Autotools tree you configured
  in place is built there. A vcpkg toolchain you pass yourself, by `-D`, environment or preset, is left as it is.
  A manifest that cannot be used (vcpkg missing, or `vcpkg.json` with Meson) is an error; `--provider none`
  leaves dependencies to the build, and then `--offline`, `--locked` and `--refresh` are refused, as they
  are for a `--build-dir` anpcx did not configure.
- **Presets:** `inherits` and `include` are followed, source, preset name and environment macros are expanded; build presets are not read. A
  toolchain file the preset names is included by the provider's, so both apply. When the build type of a
  preset cannot be read or has no provider equivalent, pass `--debug` or `--release`.
- **Resolution:** `--resolution`, or `resolution` in `[package]`, says how far anpcx may go to make dependencies fit.
  `compatible` (default) may take an older release of a package that has no version. `newest` never does, and reports
  the clash. `exact` requires an exact version for every dependency. vcpkg takes versions from one baseline and has no
  such clash, so there `compatible` and `newest` behave alike. A version you give is never changed, and each package
  can have its own: `anpcx add fmt@11.0.2`.
- **Lock modes:** `--locked` fails rather than change `anpcx.lock`; `--offline` contacts no Conan
  remote, and takes vcpkg packages from the local binary cache only; `--frozen` is both. CMake's own vcpkg run cannot
  be restricted, so for a `vcpkg.json` project anpcx installs first and turns that run off.
- **vcpkg versions:** vcpkg has no lockfile. For `anpcx.toml`, `anpcx.lock` holds the baseline, which fixes every port;
  `update` moves it to the commit your vcpkg checkout is at, so `git pull` there first. A `vcpkg.json` project is pinned
  by the baseline in its own files: `lock` adds a missing one and `update` moves it. vcpkg works out the value on a
  copy, and only that value changes in your file.
- **Trust:** `build`, `run`, `test`, `sync` and `lock` execute code from the project and from Conan
  recipes. There is no sandbox. Only `inspect` is read-only.

## Development

[CLAUDE.md](CLAUDE.md) · [ARCHITECTURE.md](docs/ARCHITECTURE.md) · [ROADMAP.md](docs/ROADMAP.md) ·
[STATUS.md](docs/STATUS.md) · [CONTRIBUTING.md](docs/CONTRIBUTING.md) · [SECURITY.md](docs/SECURITY.md) · MIT

## Agent skills

This repository uses [cpp-skills](https://github.com/andrian-maksym-balaichuk-dev/cpp-skills). Coding agents follow the rule in [CLAUDE.md](CLAUDE.md).
