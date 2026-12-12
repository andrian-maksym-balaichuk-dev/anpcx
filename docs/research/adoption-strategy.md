# Adoption strategy

1. **Entry without commitment:** `cx build` in an existing CMake repository, nothing to edit.
2. Then `cx run file.cpp --with fmt` for experiments.
3. Only then `cx.toml` for new projects.

Barriers: trust in a skip rule (documented in ADR 4), needing Conan for dependencies, no Windows.

## Name
`cx` should not be published:
- Homebrew's `cx` is Coralogix's CLI, so the executables collide.
- [cortex](https://github.com/AKJ7/cortex) is a C/C++ tool named `cx` with `cx.toml`.
- [caxe](https://docs.rs/caxe/latest/caxe/) also appears to use `cx` and `cx.toml`.

The working name stays until the owner picks a new one. Candidates have not been researched.
