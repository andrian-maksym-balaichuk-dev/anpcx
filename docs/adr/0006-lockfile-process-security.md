# ADR 6: Lockfile, processes and trust

**Context.** Builds must be reproducible and third-party input cannot be trusted.
**Decision.** `anpcx.lock` is a Conan lockfile. Processes start with `posix_spawnp` and an argument vector. Names and versions are restricted to a safe character set. Writes are atomic; concurrent builds of one project take a file lock. No sandbox is claimed.
**Alternatives.** An own lock format; `system()`.
**Trade-offs.** The lockfile is tied to Conan.
**Consequences.** A second provider needs its own lock story.
**Validation.** Unit tests reject injection strings; end-to-end tests cover `--locked` and concurrent builds.
