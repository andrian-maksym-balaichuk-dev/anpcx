# Changelog

## 0.1.0 (unreleased)
- Added `anpcx plan` and `anpcx support`.
- Changed: providers, build systems, generators and compiler caches are registered components; the
  planner selects them once and the build follows that plan.
- Fixed: a vcpkg manifest beside a Meson project is reported as ignored instead of dropped silently.
- Fixed: `sync`, `lock` and `update` reject an impossible request before writing anything.
- First working version: see the support matrix in the README.
- Linux: builds and passes the tests with GCC and Clang on Ubuntu, Debian, Fedora and Alpine (arm64).
- macOS: the `dist-macos` preset builds a binary that needs no Homebrew libraries.
- Fixed: `--refresh` rewrote an environment another project's build could be reading.
- Fixed: `cache clean` and `clean` could delete files under a running build.
- Fixed: concurrent runs could start Conan in parallel, or overwrite each other's single-file conanfile.
- Fixed: a damaged environment record ended in an error instead of a reinstall.
- Fixed: single-file debug builds on macOS left a temporary `.dSYM` directory behind each time.
- Fixed: `--target` with `--jobs` failed on Alpine, whose `ninja` is samurai.
- Fixed: compiler cache statistics were missing with ccache older than 4.10.
