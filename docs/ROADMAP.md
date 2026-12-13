# Roadmap

Done: existing CMake and Meson projects, ccache/sccache, profiling, Conan and vcpkg with CMake, `anpcx.toml`, single files,
macOS, Linux and Windows.

Next, in order:
1. Run the whole CI matrix on the release commit; trademark search for the name; publish 0.1.0.
2. vcpkg features and registries in `anpcx.toml`; vcpkg with Meson and single files through pkg-config.
3. `config` with user and local files; managing Conan remotes and profiles; `why` for build decisions.
4. Tests and library targets for `anpcx.toml` projects.
5. Trim the no-op overhead over plain Ninja.
6. Shared ccache hits across checkouts (`base_dir`), measured first.

Not planned until measurements justify them: own resolver, own artifact store, registry,
distributed builds.
