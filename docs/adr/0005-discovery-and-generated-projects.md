# ADR 5: Discovery and generated projects

**Context.** Existing repositories must work unchanged; new projects and single files need no build script.
**Decision.** Nearest `cx.toml`, else the outermost `CMakeLists.txt` inside the Git repository; without a repository only the current directory. Target data comes from the CMake File API, never from parsing CMake. Without a `CMakeLists.txt`, CX generates one in `.cx/gen`.
**Alternatives.** A second build engine for single files.
**Trade-offs.** A first single-file build pays a CMake configure.
**Consequences.** Header tracking and incrementality come from Ninja. Removing CX from a `cx.toml` project needs a hand-written `CMakeLists.txt`.
**Validation.** End-to-end tests: nested, read-only, subdirectory, single C and C++ files.
