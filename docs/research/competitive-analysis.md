# Competitive analysis

Only the first table was checked (2026-12-12). Issue counts and maintenance status were not
surveyed except where shown.

## Verified

| Project | Facts | Source |
|---|---|---|
| cortex | Binary `cx`, manifest `cx.toml`, "in the spirit of Cargo and uv", generates CMake. 11 stars, 16 commits. Windows tested only in CI. | https://github.com/AKJ7/cortex |
| caxe | Zero-config C/C++ build tool, `cx.toml`, examples use `cx run`; version 0.3.8. | https://docs.rs/caxe/latest/caxe/ |
| Cabin | Cargo-like build and package manager, pre-1.0, 1.5k stars. | https://github.com/cabinpkg/cabin |
| Coralogix CLI | Homebrew formula `cx`. | `brew info cx` |

## Background knowledge, not re-checked

| Tool | What CX takes from it | Gap CX targets |
|---|---|---|
| uv, Cargo | one entry point, lockfile, run-a-file | no C++ equivalent is dominant |
| Conan, vcpkg | reuse as providers | need toolchain wiring by hand |
| CMake, Ninja | reuse | flags, cache and presets to set up yourself |
| ccache, sccache | reuse | must be enabled per build |
| Xmake, Meson, Cabin, cortex | run-a-file and add-package ergonomics | ask the project to adopt their build description |
| Bazel, Buck2, Nix, Pixi | content-addressed thinking | heavy migration or own ecosystem |
| mold, lld | candidates for linking | not integrated; not measured |
| BuildCache, remote execution | later, if measured | out of scope |

Not looked at: Porters, PAIN, CPM.

## Decision
The crowded space is "new C++ package manager with its own manifest". CX leads with the existing
repository: no migration, same build, caching and dependencies wired up.
