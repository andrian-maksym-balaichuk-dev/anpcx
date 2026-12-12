# Technical feasibility

Verified by building it:
- CMake File API gives executable targets without parsing CMake.
- `conan install --format=json` gives package folders and CMake target names; `-g CMakeToolchain`
  with `tools.cmake.cmaketoolchain:user_presets=` leaves the source tree untouched.
- `CCACHE_STATSLOG` gives per-build hit counts, unaffected by other builds.
- `CMAKE_<LANG>_COMPILER_LAUNCHER` as an environment variable adds a cache without overriding a
  project's own setting ([CMake docs](https://cmake.org/cmake/help/latest/envvar/CMAKE_LANG_COMPILER_LAUNCHER.html)).

Found on the way:
- Conan 2.26.2 lists `apple-clang` only up to 17, older than the installed Apple clang 21, so anpcx uses
  the user's Conan profile instead of generating one.

Open: Windows process handling and Visual Studio generators; vcpkg manifest mode.
