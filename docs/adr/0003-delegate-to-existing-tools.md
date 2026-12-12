# ADR 3: Delegate resolution, artifacts and compiler caching

**Context.** Conan already resolves versions and stores binaries by package ID; ccache already caches compilations.
**Decision.** CX has no resolver and no artifact store. Cache identity and ABI compatibility are Conan's package ID and ccache's hash. CX never reuses a binary by its own judgement.
**Alternatives.** A native content-addressable store.
**Trade-offs.** Behaviour and limits are those of the tools, e.g. ccache misses across different checkout paths by default.
**Consequences.** `cx cache clean` leaves ccache and Conan caches alone.
**Validation.** `tests/e2e.sh` checks ccache hits after a clean; `e2e_conan.sh` checks install reuse.
