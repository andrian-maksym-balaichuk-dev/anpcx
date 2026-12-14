# Benchmarks

## Comparing with a baseline

```bash
benchmarks/baseline.py f7a35dd                 # builds that commit into out/baselines/<sha>/
cmake --workflow --preset dist-macos
benchmarks/run.py out/dist/bin/anpcx --baseline out/baselines/f7a35dd79e/anpcx --runs 300 --only no-op --only sync
```

Both binaries run on their own fixtures in one random order. A difference counts when p < 0.01 (Mann-Whitney U),
per scenario; scenarios are never averaged. The report records each binary's commit, dirty flag and SHA-256, the
tool versions, the machine and a hash of the fixtures. The process count is what anpcx itself started.

## The environment regression, reproduced

2026-12-14, Apple M4, 300 interleaved runs, `dist-macos`, `f7a35dd` against `4dac2cd`: a no-op build is 0.11 ms
slower (p = 6e-6) and an unchanged `sync` 0.09 ms slower (p = 7e-12).
[Raw samples](../../benchmarks/results/macos/2026-12-14T124254+0000.json).

`main` at `eb00f19` with the process counter, against `f7a35dd`, 100 runs: `sync` is a further 0.14 ms slower
(p = 2e-4) and a new project's `sync` 0.26 ms (p = 3e-7).
[Raw samples](../../benchmarks/results/macos/2026-12-14T124631+0000.json).

## Component settings, against `f7a35dd`

2026-12-14, Apple M4, 100 interleaved runs, `dist-macos`, the uncommitted M00/M01 tree against `f7a35dd`: `sync` is
0.16 ms slower (3.27 to 3.43 ms) and a new project's `sync` too; a no-op build is 0.16 ms slower, and the
`anpcx.toml` no-op build shows no clear difference. The same `sync` cost was already there before M01.
Against `eb00f19`, 200 runs, the no-op builds show no clear difference (+0.11 ms, p = 0.015; +0.05 ms, p = 0.08).
[Raw samples](../../benchmarks/results/macos/2026-12-14T173038+0000.json),
[against `eb00f19`](../../benchmarks/results/macos/2026-12-14T174857+0000.json).

## Targets and environments, against `4dac2cd`

2026-12-13, Apple M4, macOS 27, `dist-macos` binaries, the new one at `15b62b6`, 30 runs per scenario
([new](../../benchmarks/results/macos/2026-12-13T223529+0000.json),
[baseline](../../benchmarks/results/macos/2026-12-13T223553+0000.json), cold and warm:
[new](../../benchmarks/results/macos/cold-warm-head.txt),
[baseline](../../benchmarks/results/macos/cold-warm-4dac2cd.txt)).

- **One regression:** a build with nothing to do takes about 0.1 ms longer (3.91 to 4.01 ms, 300 interleaved runs of
  each, p < 0.001). Every command now resolves which compiler environment it is in.
- Unchanged `sync` was 0.1 ms slower in the 30-run comparison (p = 0.01); not measured interleaved.
- No other `run.py` scenario differed at p < 0.05. The two binaries ran one after the other there.
- The cold and warm runs were hours apart, so their lower figures for both sides say nothing about anpcx.

## Orchestration and dependency overhead

fmt 12.1.0 from Conan, warm caches, Apple M4, macOS 27, `dist-macos` binary, Conan 2.26.2,
Source commit and samples are in the raw file.
30 runs per scenario in one random order. 2026-12-13, one desktop machine **with other applications
running** (load average 5), so treat small differences as noise.
[Raw samples](../../benchmarks/results/macos/2026-12-13T134225+0000.json).

| Scenario | median ms | p90 ms | p95 ms | peak RSS MiB |
|---|---|---|---|---|
| anpcx --version | 2.5 | 3.1 | 3.2 | 2 |
| no-op build, ninja | 4.4 | 4.9 | 4.9 | 3 |
| no-op build, cmake --build | 10.0 | 11.1 | 11.1 | 10 |
| no-op build, anpcx build | 7.3 | 8.2 | 8.2 | 3 |
| unchanged dependencies, conan install | 229.4 | 256.0 | 256.1 | 53 |
| unchanged dependencies, anpcx sync | 3.3 | 3.9 | 4.0 | 2 |
| new project with cached dependencies, conan install | 232.6 | 263.1 | 283.0 | 53 |
| new project with cached dependencies, anpcx sync | 4.0 | 4.5 | 4.5 | 2 |
| cached single file, anpcx run | 6.0 | 6.9 | 7.1 | 3 |
| cached single file with fmt, anpcx run | 14.7 | 15.5 | 15.8 | 4 |

- `conan install` runs with the arguments anpcx itself passes for the same project.
- The `sync` gain is anpcx's own: when its recorded inputs are unchanged it does not start Conan.
  It is not a faster Conan, and Conan re-checks things on each run that anpcx takes from its record
  ([known limits](../STATUS.md)).
- A cached single file took 5.2 ms, and 11.6 ms with fmt, the day before. It now also checks the libraries and the headers
  that could come first.
- The binary is 711 KiB.
- vcpkg, Xmake, sccache and uv-style tools were not measured. No claim is made against them.

Reproduce (downloads fmt into a throwaway Conan home):

```bash
cmake --workflow --preset dist-macos
benchmarks/run.py out/dist/bin/anpcx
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

## Header checks of single files (2026-12-14)

Against `e3b4c80`, macOS arm64, 60 interleaved runs
([samples](../../benchmarks/results/macos/2026-12-14T192944+0000.json)). Following the compiler's own directories
and `__has_include` costs +0.27 ms on a cached single file (significant) and +0.12 ms with fmt (not significant).
The other scenarios show no significant difference. A first version that searched those directories by name cost
+0.9 and +3.8 ms and was replaced before this measurement.

## Error codes and JSON documents (2026-12-14)

Against `7544da0`, macOS arm64, 200 interleaved runs: startup +0.13 ms, unchanged `sync` +0.11 ms, cached single
file with fmt +0.30 ms, all significant. The binary grew by 83 KB (5%); the cause is not isolated. A 60-run pass of
every scenario is in [samples](../../benchmarks/results/macos/2026-12-14T224153+0000.json).

## Reproduce

```bash
git clone --depth 1 --branch 12.1.0 https://github.com/fmtlib/fmt.git /tmp/fmt
cmake --workflow --preset release
out/release/benchmarks/anpcx_benchmarks out/release/bin/anpcx /tmp/fmt 9
```

## 2026-12-15: the no-op paths against `4dac2cd`

Apple M4, 200 interleaved runs, `dist-macos`, `e30a30b` against `4dac2cd`, a loaded desktop (raw samples:
`benchmarks/results/macos/2026-12-14T234758+0000.json`).

| Scenario | `4dac2cd` ms | `e30a30b` ms | verdict |
|---|---:|---:|---|
| `anpcx.toml` no-op | 13.36 | 5.53 | faster |
| Plain CMake no-op | 5.18 | 5.47 | slower |
| Conan project no-op | 6.75 | 6.76 | same |
| Unchanged `sync` | 3.33 | 3.25 | same |
| `--version` | 2.48 | 2.56 | slower |

- The `anpcx.toml` no-op starts one process (Ninja) and is level with a plain CMake project.
- A plain CMake no-op makes 9 more `stat` calls than at `4dac2cd`, out of about 200: the compiler lookup and the
  environment record. That is microseconds, so the counts do not explain the difference.
- A copy of the `4dac2cd` binary measured against itself differed by up to 0.17 ms (p = 0.18), so differences of
  that size are not reliable here. A `-Os` build smaller than the old binary still started 0.08 ms slower, so the
  size of the binary is not the cause either.

