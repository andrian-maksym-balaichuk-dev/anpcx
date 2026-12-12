# ADR 2: Modules, adapters and providers

Superseded by [ADR 8](0008-compile-time-composition.md).

**Context.** The specification asks for replaceable build adapters and package providers.
**Decision.** Four static libraries with one-way dependencies. Concrete CMake and Conan code, no interfaces yet.
**Alternatives.** Abstract `BuildAdapter` and `PackageProvider` from the start.
**Trade-offs.** The second implementation needs a refactor; until then there is nothing speculative to maintain.
**Consequences.** `build` depends directly on Conan types.
**Validation.** CMake target links enforce the direction. Revisit with vcpkg.
