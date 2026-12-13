# Roadmap

Done: existing CMake and Meson projects, ccache/sccache, profiling, Conan, vcpkg with CMake, `anpcx.toml`, single files,
macOS, Linux and Windows.

Next, in order:
1. Run the whole CI matrix on the release commit; trademark search for the name; publish 0.1.0.
2. Tests and library targets for `anpcx.toml` projects; `tree` and `why`.
3. Trim the no-op overhead over plain Ninja.
4. Shared ccache hits across checkouts (`base_dir`), measured first.

Not planned until measurements justify them: own resolver, own artifact store, registry,
distributed builds.
