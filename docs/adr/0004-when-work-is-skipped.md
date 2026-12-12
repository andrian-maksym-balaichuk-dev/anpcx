# ADR 4: Skip rules and cache identity

**Context.** Skipping configure is the main saving, and unsafe if an input is missed.
**Decision.** Fingerprint what anpcx controls: CMake binary, arguments, compiler-related environment, compiler binaries from `CMakeCache.txt`, preset files, Conan toolchain. `CMakeLists.txt` changes are left to the generated build. A changed fingerprint reconfigures anpcx's own directory with `--fresh`. The Conan step is keyed on recipe, lockfile, build type, standard, Conan binary and configuration, the C and C++ compilers and the user toolchain path. An environment is reused only if its package folders exist and its generated files and package manifests are unchanged.
**Alternatives.** Always run CMake (slower); hash all CMake inputs (duplicates CMake).
**Trade-offs.** `--fresh` recompiles after a flag change; ccache softens it. Unlisted environment variables do not trigger a configure, as with plain CMake.
**Consequences.** `--include`d preset files disable the skip.
**Validation.** End-to-end tests cover header, `CMakeLists.txt` and `CXXFLAGS` changes.
