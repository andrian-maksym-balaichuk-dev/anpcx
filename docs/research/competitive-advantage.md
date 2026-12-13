# Competitive advantage

2026-12-12. Based on [competitive-analysis.md](competitive-analysis.md) (sources there),
[BENCHMARKS.md](../performance/BENCHMARKS.md) and anpcx's own code. No competitor was run, so every
comparison is on documented features.

## Where anpcx has no advantage

| Area | State | Who is ahead |
|---|---|---|
| Speed against tuned CMake + Ninja + ccache | none: warm 1661 vs 1642 ms; no-op 8.4 vs 4.9 ms for plain Ninja in the orchestration run, 10.5 vs 4.0 ms in the earlier cold/warm run ([BENCHMARKS.md](../performance/BENCHMARKS.md)) | hand setup |
| Resolution, registry, binaries | delegated to Conan, including its greedy resolver | uv-style solvers (cortex: PubGrub), Conan itself, vcpkg |
| Platforms | macOS arm64 and Linux arm64 (containers) tested; Linux x86-64 untested on hardware; no Windows | Xmake, CMake, vcpkg, BuildCache |
| Build engine, remote cache, distribution | none | Xmake, Bazel, Buck2, sccache |
| Existing non-CMake projects | detected only | Xmake TryBuild |
| Existing vcpkg projects | toolchain passed by hand | vcpkg itself, PAIN (new projects) |
| Single-file run with dependencies as an idea | copied from uv; not unique in style | uv (Python); C++ equivalents in other tools nv |
| Toolchain management | none | Pixi, Nix |
| C++20 modules | nothing specific | cmod (claimed), Xmake (nv) |
| Maturity, users | unreleased; name collides with other tools | all established tools |

## Where it may have one

Each holds against an untuned default setup, not against an expert's.

| Advantage | Evidence | Weakness |
|---|---|---|
| Existing CMake repository, no edits, Conan wired in | README; `-g CMakeToolchain` without touching the source tree | Xmake TryBuild and `porters init` also accept existing projects; CPM needs only CMake edits |
| Compiler cache on by default, without overriding the project | fmt cold about 17 s, warm 1.7 s (ccache's gain) | one line of CMake configuration; Xmake also caches by default |
| One command that does not re-run `conan install` and configure when nothing changed | saving over running them by hand each time was not measured | slower than `cmake --build` (10.5 vs 9.4 ms) and plain Ninja (4.0 ms): 1 to 6 ms of overhead |
| Keeps standard tools: stop using anpcx and the project is unchanged | no own format for CMake projects | a feature of being small, easy to copy |
| `profile build`, `inspect` without running project code | implemented | unique-ness nv |
| Small, MIT, no runtime besides the tools | about 3,100 lines in `src/` and `apps/` | Conan still needs Python |

## Positioning

Say "the setup you would have configured by hand, on the repository you already have".
Do not say faster, a package manager, or a build system.

## What would create a real difference

In order, all unproven: safe concurrent use of a shared Conan home (done for anpcx processes)
([concurrency-analysis.md](concurrency-analysis.md)), which Conan does not give; vcpkg manifest
projects with the same zero-edit flow; measured savings across checkouts.
