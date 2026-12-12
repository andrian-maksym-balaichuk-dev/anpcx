# Performance opportunities

| Opportunity | Evidence | Decision |
|---|---|---|
| Compiler cache on by default | fmt rebuild: about 17 s to 1.7 s (measured) | done |
| Skip configure and Conan when unchanged | no-op is 10.5 ms (measured) | done |
| Run Ninja directly | 17.3 to 10.5 ms (measured) | done |
| Skip CMake configure on a clean rebuild | about 1.2 s of the 1.7 s warm build (measured) | open; hard to do safely |
| ccache `base_dir` for hits across checkouts | hypothesis | measure first |
| Faster linker, PCH, unity builds | hypothesis; changes build semantics | advise only, never automatic |
| Memory-aware scheduling, remote cache | hypothesis | not before evidence |

No performance advantage over a hand-configured setup was found. The advantage is over the
default setup, which usually has no compiler cache.
