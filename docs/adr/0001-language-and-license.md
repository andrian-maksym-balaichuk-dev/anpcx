# ADR 1: C++23, MIT

**Context.** A fast native tool with no runtime dependency, maintained by C++ developers.
**Decision.** C++23, `std::expected` for recoverable errors, MIT license. One library dependency: nlohmann/json.
**Alternatives.** Rust (stronger tooling for this job, but not the project's audience or template); Apache-2.0 (patent grant).
**Trade-offs.** Needs GCC 14+ or Clang 18+ to build. MIT has no explicit patent grant.
**Consequences.** POSIX process code is written by hand; Windows needs its own.
**Validation.** `anpcx --version` starts in about 6 ms.
