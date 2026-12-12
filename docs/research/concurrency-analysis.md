# Concurrency analysis

2026-12-12. From reading `src/` and `apps/anpcx/`. anpcx starts no threads and runs one child process at
a time (`Run` waits). The safety section reflects the fixes made after the first reading.

## The build pipeline is a dependency chain

| Step | Needs | Parallel with others? |
|---|---|---|
| `conan install` | manifest, profile | no: configure needs its toolchain |
| configure | toolchain, direct dependencies | no: the build needs its output |
| Ninja | `CMakeCache.txt` | parallel inside |
| ccache statistics, File API, run | finished build | no |

## Already parallelised by the tools

| Work | Who | Source |
|---|---|---|
| Compile and link steps | Ninja, by core count; anpcx passes `-j` only on request | [manual](https://ninja-build.org/manual.html) |
| Makefile generator | anpcx sets jobs to the core count (`ParallelJobs`) | code |
| Dependency downloads | Conan `core.download:parallel` = cores | [conf](https://docs.conan.io/2/reference/config_files/global_conf.html) |
| Compiling one dependency from source | Conan `tools.build:jobs`; anpcx's `-j` is **not** forwarded to Conan | [conf](https://docs.conan.io/2/reference/config_files/global_conf.html), `InstallArguments` |
| Building several dependencies at once | nobody locally; CI can dispatch `graph build-order` levels | [tutorial](https://docs.conan.io/2/ci_tutorial/products_pipeline/build_order.html) |

## Independent work left inside anpcx

| Work | Where | Worth it? |
|---|---|---|
| Tests | `RunTests` passes `-j` only with `--jobs`; manifest `jobs` ignored; `CTEST_PARALLEL_LEVEL` still applies | ctest's default without `-j` is not documented on the pages read (nv); if serial, this is the gap. Manifest `jobs` matters only for a project with both `anpcx.toml` and `CMakeLists.txt`, since `test` refuses generated projects |
| Debug and Release builds of one project | `Build` locks `.anpcx/lock` per project, not per build directory | separate build trees, but they share `gen/`, `conanfile.txt` and `.gitignore` in `.anpcx/`; keep unless users ask |
| Six `--version` calls | `Doctor` | no: diagnostics only |
| `FileStamp` of headers, `ReadTree` of Conan profiles | `IsUpToDate`, `InputKey` | no, unless measured |
| Single-file run | `BuildScript`: one compiler call that compiles and links | nothing to split; [ccache does not cache it](https://ccache.dev/manual/latest.html), anpcx's own binary cache does |

## Concurrency safety (matters more than speed)

The first reading found four gaps, since fixed: no lock around Conan's
[non-concurrent cache](https://docs.conan.io/2/knowledge/guidelines.html), no project lock in `sync`, `lock`
and `update`, two `run file.cpp --with` calls sharing one conanfile, and no format version in the
environment key. The locks are listed in [ARCHITECTURE.md](../../ARCHITECTURE.md);
`tests/integration/` checks concurrent builds, single-file runs, cleaning and Conan runs.

| Remaining risk | Where |
|---|---|
| A `conan` started by hand, or another tool, is not covered by anpcx's per-home lock | `ConanLock` |
| A failed lock is checked only in `Build` and `InstallShared`; other callers proceed unlocked | `Commands.cpp`, `Script.cpp` |
| Nothing tests a process killed during an install, or a full disk | `InstallShared` |

## Conclusion

Do not add a scheduler. Ninja and Conan own the parallel work. Check ctest's default before changing
test jobs.
