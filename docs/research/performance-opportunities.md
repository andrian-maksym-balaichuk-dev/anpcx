# Performance opportunities

2026-12-12. "Measured" refers to [BENCHMARKS.md](../performance/BENCHMARKS.md) and earlier runs on one
machine. Everything else is a hypothesis from reading code or documentation; nothing new was run.

## Done

| Opportunity | Evidence |
|---|---|
| Compiler cache on by default | fmt rebuild about 17 s to 1.7 s (measured) |
| Skip configure and Conan when unchanged | no-op is 10.5 ms (measured) |
| Run Ninja directly | 17.3 to 10.5 ms (measured) |

## Open

| Opportunity | Evidence | Decision |
|---|---|---|
| Skip CMake configure on a clean rebuild | about 1.2 s of the 1.7 s warm build (measured) | open; hard to do safely |
| `anpcx test` runs tests in parallel | `-j` reaches ctest only when given; ctest's default without it is nv; manifest `jobs` is ignored (only matters with both `anpcx.toml` and `CMakeLists.txt`) ([CTest](https://cmake.org/cmake/help/latest/manual/ctest.1.html), [variable](https://cmake.org/cmake/help/latest/envvar/CTEST_PARALLEL_LEVEL.html)) | pass the manifest value; a parallel default can break unsafe tests, so decide explicitly |
| ccache `base_dir` / `SCCACHE_BASEDIRS` for hits across checkouts | documented ([ccache](https://ccache.dev/manual/latest.html), [sccache](https://github.com/mozilla/sccache)); debug info also involves `hash_dir` | measure first |
| Cheaper no-op: `.ninja_log` is read before and after every build | `Compile` in `src/build/Build.cpp`; cost grows with the project | measure on a large log |
| Cheaper no-op: Conan input key re-reads all profiles and extensions | `InputKey` in `src/package/Conan.cpp` | measure first; never key on less |
| Faster linker (`CMAKE_LINKER_TYPE`: lld, mold) | [CMake 3.29+](https://cmake.org/cmake/help/latest/variable/CMAKE_LINKER_TYPE.html); [lld's own numbers](https://lld.llvm.org/) are against GNU linkers, not Apple's | advise only, never automatic |
| PCH, unity builds | changes build semantics | advise only |
| Parallel builds of independent Conan packages | [`graph build-order`](https://docs.conan.io/2/ci_tutorial/products_pipeline/build_order.html); the cache is [not concurrent](https://docs.conan.io/2/knowledge/guidelines.html) | no |
| Memory-aware scheduling, remote cache | none | not before evidence |

## From uv

| uv technique | Applies? |
|---|---|
| Parallel metadata fetch, PubGrub ([resolver](https://docs.astral.sh/uv/reference/internals/resolver/)) | no: resolution is Conan's (ADR 3) |
| Versioned cache buckets ([cache](https://docs.astral.sh/uv/concepts/cache/)) | done: the shared `envs/` key carries a format version |
| Concurrent-safe cache | done for anpcx processes, including the Conan home; `conan` run by hand is not covered |
| Link files from a global cache | no: Conan packages are already used in place |

No performance advantage over a hand-configured setup was found. The advantage is over the
default setup, which usually has no compiler cache.
