# Architecture

```text
apps/anpcx  ->  build  ->  package  ->  system  ->  core
```

| Module | Responsibility |
|---|---|
| `core` | manifest, package specs, SHA-256, `.ninja_log` diff. Pure functions. |
| `system` | process spawning (no shell), atomic writes, file lock, cache location. |
| `package` | Conan: install, lock, skip when inputs are unchanged. |
| `build` | project discovery, CMake configure and build, File API, ccache statistics. |
| `apps/anpcx` | options, commands, output. |

`build` flow: find project → lock `.anpcx/lock` → Conan (skipped if unchanged) → generate
CMakeLists for `anpcx.toml` projects and single files → configure if the fingerprint changed →
run Ninja (or `cmake --build`) → read ccache statistics.

## Sharing between processes

All coordination is by advisory file locks, so it holds between independent anpcx processes:

| Lock | Held | Protects |
|---|---|---|
| `<cache>/use.lock` | shared by build, single file and `sync`; exclusive by `cache clean` | cached files in use |
| `.anpcx/lock` | build, `sync`, `lock`, `update`, `clean` | one project's state |
| `<cache>/envs/<key>.lock` | while filling an environment | one install per set of inputs |
| `$CONAN_HOME/anpcx.lock` | around each Conan run | Conan's cache, which is not safe for concurrent use |
| `<cache>/scripts/<id>/lock` | while building one single file | its conanfile, lockfile and binary |

A published environment is never rewritten: a forced or repaired install goes into a new directory.
anpcx starts no threads; Ninja and Conan own the parallel work
([analysis](docs/research/concurrency-analysis.md)).

There are no abstract provider or adapter interfaces yet: with one implementation each they would
be guesses. They are extracted when the second one is written ([ADR 2](docs/adr/0002-architecture.md)).
