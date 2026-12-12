# Competitive analysis

Research date: 2026-12-12; every URL was accessed then. Nothing was installed or run: this is
documentation and repository metadata only. Pages were read through a summarising fetcher, so
re-read a source before quoting it. "nv" means not verified.

Versions and licences come from `github.com/<repo>/releases/latest` and `api.github.com/repos/<repo>`
unless another URL is given. A GPL tool may be run as a separate process; copy no code from it into
MIT-licensed anpcx. Permissive code (MIT, Apache-2.0, BSD, zlib) may be reused with its notices kept.

## Package and project tools

| Tool | Version, date | License | Architecture | Resolution | Parallelism and cache | Existing projects; platforms | Bottlenecks, open issues | Learn / reuse | Sources |
|---|---|---|---|---|---|---|---|---|---|
| uv (Python; the model) | 0.13.15, 2026-12-12 | Apache-2.0 (API) | one Rust binary | PubGrub, forks on markers, prefetches metadata | 50 concurrent downloads; source builds and installs default to the core count; versioned cache buckets, safe for concurrent readers and writers, links files into environments | not C++; platforms nv | top requests: task runner [#5903](https://github.com/astral-sh/uv/issues/5903), upgrade [#6794](https://github.com/astral-sh/uv/issues/6794) | cache versioning and concurrency; `run --with`, inline script metadata | [release](https://github.com/astral-sh/uv/releases/latest), [resolver](https://docs.astral.sh/uv/reference/internals/resolver/), [cache](https://docs.astral.sh/uv/concepts/cache/), [settings](https://docs.astral.sh/uv/reference/settings/), [scripts](https://docs.astral.sh/uv/guides/scripts/) |
| Conan 2 | 2.35.0, 2026-11-30 | MIT | Python; recipes, profiles, package IDs | greedy depth-first, no backtracking; conflicts are errors | `core.download:parallel` = cores; `tools.build:jobs` = max CPUs; `graph build-order` lets CI dispatch independent builds | CMakeDeps / CMakeToolchain; platforms nv | cache is **not** concurrent ([#15840](https://github.com/conan-io/conan/issues/15840)) | anpcx's provider; run it, do not reimplement | [release](https://github.com/conan-io/conan/releases/latest), [FAQ](https://docs.conan.io/2/knowledge/faq.html), [conf](https://docs.conan.io/2/reference/config_files/global_conf.html), [guidelines](https://docs.conan.io/2/knowledge/guidelines.html), [build-order](https://docs.conan.io/2/ci_tutorial/products_pipeline/build_order.html) |
| vcpkg | ports 2026.10.16 (2026-10-20); tool 2026-11-30 | MIT | ports built from source | minimal version selection with baselines, no SAT | binary cache on by default (folder, NuGet, cloud); port-level parallel builds nv | manifest mode plus CMake toolchain; Windows, Linux, macOS paths documented | manifest mode slows no-op builds [#14025](https://github.com/microsoft/vcpkg/issues/14025); debug/release split [#1626](https://github.com/microsoft/vcpkg/issues/1626) | second provider candidate; baseline idea | [ports](https://github.com/microsoft/vcpkg/releases/latest), [tool](https://github.com/microsoft/vcpkg-tool/releases/latest), [versioning](https://learn.microsoft.com/en-us/vcpkg/users/versioning.concepts), [binary cache](https://learn.microsoft.com/en-us/vcpkg/users/binarycaching), [manifest](https://learn.microsoft.com/en-us/vcpkg/concepts/manifest-mode) |
| Xmake / Xrepo | v3.1.3, 2026-12-02 | Apache-2.0 | Lua-scripted; own build engine | semver ranges; optional lockfile (`package.requires_lock`) | parallel; built-in local and remote compile cache, distributed compile | **TryBuild runs CMake, Meson, Make and others without `xmake.lua`**; very wide platform list | XDG directories [#4577](https://github.com/xmake-io/xmake/issues/4577) | closest broad competitor; package ergonomics | [repo](https://github.com/xmake-io/xmake), [packages](https://xmake.io/guide/package-management/using-official-packages.html), [cache](https://xmake.io/guide/extras/build-cache.html), [trybuild](https://xmake.io/guide/extras/trybuild-3rd-sourcecode.html) |
| Cabin | 0.18.0, 2026-11-02; pre-1.0 | Apache-2.0 | own manifest, "conventional C/C++ projects" | nv (docs site refused the fetch) | nv | own project model; CMake reuse nv | C++ modules [#1505](https://github.com/cabinpkg/cabin/issues/1505) | Cargo-style CLI | [repo](https://github.com/cabinpkg/cabin), [release](https://github.com/cabinpkg/cabin/releases/latest) |
| Porters | 0.0.1, 2025-11-06; 5 stars | Apache-2.0 | `porters.toml`, delegates to Conan, vcpkg, XMake, own registry | semver, cycle and conflict detection | `-j`; global cache `~/.porters` | `porters init` detects 14 build systems | early | its detection list | [docs](https://muhammad-fiaz.github.io/Porters/print.html), [repo](https://github.com/muhammad-fiaz/Porters) |
| PAIN | v3.2, 2026-05-22; 54 stars | **GPL-3.0** | single Python file over vcpkg and CMake | vcpkg's | global vcpkg at `~/.pain` | injects an `include()` into `CMakeLists.txt`; Windows binary, others from source | edits the user's build file | no code reuse | [repo](https://github.com/omnimistic/pain), [architecture](https://github.com/omnimistic/pain/blob/master/ARCHITECTURE.md) |
| CPM.cmake | v0.43.2, 2026-09-24 | MIT | one CMake script over FetchContent | none: first added wins | source cache `CPM_SOURCE_CACHE`, no binaries | drop into any CMake project | patches [#494](https://github.com/cpm-cmake/CPM.cmake/issues/494), dependency provider [#415](https://github.com/cpm-cmake/CPM.cmake/issues/415) | works under anpcx unchanged (nv by test) | [repo](https://github.com/cpm-cmake/CPM.cmake) |
| Pixi | v0.86.0, 2026-12-03 | BSD-3-Clause | Rust (rattler), conda channels, lockfile | solver details nv | nv | ships compilers, CMake deps as conda packages; Linux, macOS, Windows | nv | whole-toolchain lockfile idea | [docs](https://pixi.prefix.dev/latest/), [release](https://github.com/prefix-dev/pixi/releases/latest) |
| Nix | tag 2.36.0, 2026-11-18 | LGPL-2.1 | derivations into an immutable store | pinned inputs | `max-jobs` x `cores`; substituters and binary caches | needs packaging the project | adoption cost (judgement) | input-addressed identity | [tags](https://github.com/NixOS/nix/tags), [store](https://nix.dev/manual/nix/latest/store/), [jobs](https://nix.dev/manual/nix/latest/advanced-topics/cores-vs-jobs) |

## Build systems

| Tool | Version, date | License | Design, parallelism, cache | Integration, platforms | Open issues | Learn / reuse | Sources |
|---|---|---|---|---|---|---|---|
| CMake | v4.5.1, 2026-11-19 | BSD-3-Clause | generator; File API for tools; `CMAKE_LINKER_TYPE` since 3.29 | the base anpcx drives; platforms nv | preset explosion [#22538](https://gitlab.kitware.com/cmake/cmake/-/work_items/22538) | run it | [release](https://github.com/Kitware/CMake/releases/latest), [File API](https://cmake.org/cmake/help/latest/manual/cmake-file-api.7.html), [linker](https://cmake.org/cmake/help/latest/variable/CMAKE_LINKER_TYPE.html) |
| Ninja | v1.13.2, 2025-11-20 | Apache-2.0 | DAG executor; parallel by default, pools, restat, jobserver since 1.13 | backend of CMake, Meson; platforms nv | timestamps vs content [#1459](https://github.com/ninja-build/ninja/issues/1459) | run it | [manual](https://ninja-build.org/manual.html) |
| Bazel | 9.3.3, 2026-11-19 | Apache-2.0 | action cache plus content-addressed store, local or remote | migration to BUILD files; platforms nv | tools outside the workspace are not tracked ([docs](https://bazel.build/remote/caching)) | cache-key discipline | [release](https://github.com/bazelbuild/bazel/releases/latest), [caching](https://bazel.build/remote/caching) |
| Buck2 | 2026-12-01 | MIT or Apache-2.0 | Rust, one incremental graph, remote-execution first | migration; open-source remote execution may be less polished | nv | single graph | [releases](https://github.com/facebook/buck2/releases), [why](https://buck2.build/docs/about/why/) |
| Meson | 1.12.1, 2026-09-22 | Apache-2.0 | own language, Ninja backend, wraps for dependencies | CMake subprojects experimental; platforms nv | C++20 modules [#5024](https://github.com/mesonbuild/meson/issues/5024) | wrap fallback idea | [release](https://github.com/mesonbuild/meson/releases/latest), [wraps](https://mesonbuild.com/Wrap-dependency-system-manual.html) |

## Caches, distribution, linkers

| Tool | Version, date | License | What it does | Limits | anpcx use | Sources |
|---|---|---|---|---|---|---|
| ccache | v4.14.4, 2026-11-30 | **GPL-3.0+** | direct and preprocessor mode; `base_dir`; remote storage helpers | only `-c` of one file; no C++20 modules | used, as a process | [manual](https://ccache.dev/manual/latest.html), [license](https://github.com/ccache/ccache/blob/master/LICENSE.adoc), [MSVC /Zi #1040](https://github.com/ccache/ccache/issues/1040), [modules #1252](https://github.com/ccache/ccache/issues/1252) |
| sccache | v0.21.0, 2026-12-04 | Apache-2.0 | client/server; local, S3, GCS, Azure, Redis, GHA; distributed compile | paths must match unless `SCCACHE_BASEDIRS`; modules Clang only | used as fallback | [repo](https://github.com/mozilla/sccache) |
| BuildCache | v0.33.2, 2026-10-06 | zlib | GCC, Clang, MSVC and more; Lua plugins; remote second level; Linux, macOS, Windows | 0.x formats may change | not detected by anpcx; usable through `CMAKE_CXX_COMPILER_LAUNCHER` | [repo](https://gitlab.com/bits-n-bites/buildcache) |
| distcc | v3.4, 2021-05-11 | **GPL-2.0** | ships preprocessed source (or preprocesses remotely in pump mode) | hosts configured by hand | later, user-configured | [repo](https://github.com/distcc/distcc) |
| icecream | 1.4, 2022-03-04 | **GPL-2.0** | distributed compile with a central scheduler | Linux, BSD, macOS | same | [repo](https://github.com/icecc/icecream) |
| mold | v3.0.0, 2026-10-05 | MIT | parallel ELF linker | macOS support nv | opt-in on Linux | [repo](https://github.com/rui314/mold) |
| lld | LLVM 23.1.7, 2026-12-02 | Apache-2.0 with LLVM exceptions | threaded ELF, COFF, Mach-O, Wasm | vendor benchmarks only | opt-in | [site](https://lld.llvm.org/), [release](https://github.com/llvm/llvm-project/releases/latest) |

## Small and emerging tools (2025-2026)

| Tool | Facts | Sources |
|---|---|---|
| cortex | v1.2.0, 2026-12-06, Apache-2.0, 11 stars. Binary `cx`, `cx.toml`, Cargo/uv-like, PubGrub, generates CMake; Windows tested only in CI. | [repo](https://github.com/AKJ7/cortex) |
| caxe | 0.3.8, 2025-12-26, MIT or Apache-2.0. Zero-config, `cx.toml`, `cx run`. | [crate](https://crates.io/crates/caxe), [docs](https://docs.rs/caxe/latest/caxe/) |
| cmod | Git-native, C++20 modules with Clang, lockfile, content-addressed artifact cache; Apache-2.0, 10 stars, v0.1.0 alpha series (release date nv). Features are the project's claims. | [repo](https://github.com/satishbabariya/cmod) |
| Coralogix CLI | Homebrew formula `cx`, 0.1.38, Apache-2.0. | [formula](https://formulae.brew.sh/formula/cx) |

Not covered: Spack, build2, Buckaroo, poac, and hands-on behaviour of anything above.

## Decision

A new C++ package manager with its own manifest is a crowded space. anpcx should keep leading with
the existing repository. That angle is not exclusive: Xmake TryBuild and `porters init` also start
from existing projects. See [competitive-advantage.md](competitive-advantage.md).
