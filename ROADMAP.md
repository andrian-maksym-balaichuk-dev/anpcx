# Roadmap

Done: existing CMake projects, ccache/sccache, profiling, Conan, `anpcx.toml`, single files.

Next, in order:
1. Publish a repository and run CI; test Linux x86-64.
2. Trademark search for the name; license notices in packages.
3. vcpkg provider (and the provider interface with it).
4. Tests and library targets for `anpcx.toml` projects; `tree` and `why`.
5. Trim the no-op overhead over plain Ninja (3.5 ms in the latest run, 6 ms in the earlier one).
6. Shared ccache hits across checkouts (`base_dir`), measured first.
7. Windows.

Not planned until measurements justify them: own resolver, own artifact store, registry,
distributed builds.
