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

There are no abstract provider or adapter interfaces yet: with one implementation each they would
be guesses. They are extracted when the second one is written ([ADR 2](docs/adr/0002-architecture.md)).
