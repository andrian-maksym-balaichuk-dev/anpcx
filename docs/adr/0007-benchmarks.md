# ADR 7: Benchmark method

**Context.** Claims need like-for-like numbers.
**Decision.** Compare against raw CMake with the same generator, compiler, flags and ccache. Report median and p90, separate caching from CX's own overhead.
**Alternatives.** Comparing with an unconfigured CMake (flattering and unfair).
**Trade-offs.** Results show CX adds overhead rather than speed.
**Consequences.** No "faster" claim.
**Validation.** `benchmarks/CxBenchmarks.cpp` reproduces [BENCHMARKS.md](../../BENCHMARKS.md).
