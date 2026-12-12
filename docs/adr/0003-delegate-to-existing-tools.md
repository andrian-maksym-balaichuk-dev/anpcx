# ADR 3: Delegate resolution, artifacts and compiler caching

**Context.** Conan already resolves versions and stores binaries by package ID; ccache already caches compilations.
**Decision.** anpcx has no resolver and no artifact store. Cache identity and ABI compatibility are Conan's package ID and ccache's hash. anpcx never reuses a binary by its own judgement.
**Alternatives.** A native content-addressable store.
**Trade-offs.** Behaviour and limits are those of the tools, e.g. ccache misses across different checkout paths by default.
**Consequences.** `anpcx cache clean` leaves ccache and Conan caches alone.
**Validation.** `tests/end_to_end/test_project.py` checks ccache hits after a clean; `test_conan.py` checks
install reuse.
