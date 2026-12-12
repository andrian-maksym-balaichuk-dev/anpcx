# ADR 8: Compile-time composition, runtime selection

**Context.** Providers, build systems, generators and compiler caches must be addable without editing
generic code. This replaces the "no interfaces yet" decision of [ADR 2](0002-architecture.md).
**Decision.** Each family has a descriptor, a concept and a table entry of function pointers. CMake
declarations generate constant registries. The planner is the only place that selects components.
**Alternatives.** Virtual base classes; runtime plugins; static self-registration.
**Trade-offs.** A component is added at build time only, and its CMake declaration is part of its code.
**Consequences.** Generic code names no concrete component. No registration runs at start-up.
**Validation.** `static_assert`s on the generated registry, contract tests over every entry,
`tests/architecture.py`.
