# Benchmarks

## Orchestration and dependency overhead

fmt 12.1.0 from Conan, warm caches, Apple M4, macOS 27, `dist-macos` binary, Conan 2.26.2,
Built from uncommitted changes on top of commit 3a21063.
30 runs per scenario in one random order. 2026-12-12, one desktop machine **with other applications
running** (load average 5 to 8), so treat small differences as noise.
[Raw samples](benchmarks/results/macos/2026-12-12T145806+0000.json).

| Scenario | median ms | p90 ms | p95 ms | peak RSS MiB |
|---|---|---|---|---|
| anpcx --version | 3.1 | 4.6 | 5.0 | 2 |
| no-op build, ninja | 4.9 | 6.6 | 6.7 | 3 |
| no-op build, cmake --build | 11.3 | 15.3 | 15.7 | 10 |
| no-op build, anpcx build | 8.4 | 10.3 | 10.3 | 3 |
| unchanged dependencies, conan install | 260.7 | 296.9 | 309.6 | 53 |
| unchanged dependencies, anpcx sync | 3.8 | 5.3 | 7.2 | 2 |
| new project with cached dependencies, conan install | 265.1 | 307.1 | 308.4 | 53 |
| new project with cached dependencies, anpcx sync | 4.8 | 6.5 | 7.2 | 2 |
| cached single file, anpcx run | 6.1 | 7.9 | 9.4 | 2 |
| cached single file with fmt, anpcx run | 12.9 | 16.8 | 21.6 | 3 |

- The `conan install` rows above used a Debug build with C++20 while anpcx resolved Release, so they
  are not a like-for-like comparison. `benchmarks/run.py` now passes the same settings; the table has
  not been re-recorded yet.
- The `sync` gain is anpcx's own: when its recorded inputs are unchanged it does not start Conan.
  It is not a faster Conan, and Conan re-checks things on each run that anpcx takes from its record
  ([known limits](STATUS.md)).
- vcpkg, Xmake, sccache and uv-style tools were not measured. No claim is made against them.

Reproduce (downloads fmt into a throwaway Conan home):

```bash
cmake --workflow --preset dist-macos
benchmarks/run.py cmake-build-dist/apps/anpcx
```

## Cold and warm builds

Measured with the earlier Homebrew Clang build of anpcx.

fmt 12.1.0 with its tests (75 steps), Apple M4, macOS 27, Homebrew Clang 21, CMake 4.2.1,
Ninja 1.13.2, ccache 4.14.4. 2026-12-12, one machine.

| Scenario | median ms | p90 ms | runs |
|---|---|---|---|
| anpcx --version | 6.4 | 7.0 | 54 |
| anpcx inspect | 6.3 | 6.8 | 54 |
| cold, cmake + ninja | 20121 | 21455 | 9 |
| cold, anpcx build --no-cache | 17869 | 18768 | 9 |
| warm ccache, cmake + ninja | 1642 | 1864 | 9 |
| warm ccache, anpcx build | 1661 | 1732 | 9 |
| no-op, cmake --build | 9.4 | 10.1 | 54 |
| no-op, ninja | 4.0 | 4.5 | 54 |
| no-op, anpcx build | 10.5 | 11.0 | 54 |

## Reading it
- **Cold:** no difference to claim. An earlier run of the same scenarios gave 17.1 s (CMake) and
  16.7 s (anpcx), so the gap above is machine noise.
- **Warm ccache:** equal. The 10x against cold is ccache's, not anpcx's.
- **No-op:** anpcx costs about 6 ms over plain Ninja. Running Ninja directly instead of through
  `cmake --build` brought it from 17.3 ms to 10.5 ms.

Not measured: dependency install times, memory, disk use, other projects, other tools
(Xmake, vcpkg, sccache).

## Reproduce

```bash
git clone --depth 1 --branch 12.1.0 https://github.com/fmtlib/fmt.git /tmp/fmt
cmake --workflow --preset release
cmake-build-release/benchmarks/anpcx_benchmarks cmake-build-release/apps/anpcx /tmp/fmt 9
```
