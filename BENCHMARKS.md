# Benchmarks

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
