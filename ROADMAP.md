# Roadmap

Done: existing CMake projects, ccache/sccache, profiling, Conan, `anpcx.toml`, single files.

Next, in order:
1. Run CI on Linux and fix what it finds.
2. Pick a new name.
3. vcpkg provider (and the provider interface with it).
4. Tests and library targets for `anpcx.toml` projects; `tree` and `why`.
5. Trim the no-op overhead over plain Ninja (about 6 ms today).
6. Shared ccache hits across checkouts (`base_dir`), measured first.
7. Windows.

Not planned until measurements justify them: own resolver, own artifact store, registry,
distributed builds.
