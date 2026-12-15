# Architecture

anpcx is composed at compile time and selects at run time ([ADR 8](adr/0008-compile-time-composition.md)).

```text
cli -> application -> contracts (build, package, generator, acceleration) -> model, integration -> platform, core
composition (generated) -> application + every concrete component
```

| Module | Responsibility |
|---|---|
| `core` | errors, `Result`, SHA-256, text. No I/O. |
| `model` | value types every layer shares: configuration, build step, cache statistics. |
| `integration` | what a provider hands a build system: toolchain file, machine file, compiler flags. |
| `platform` | processes (no shell), files, locks, environment, the host. |
| `artifact`, `config`, `workspace`, `toolchain` | shared cache, anpcx.toml, project discovery, compiler output parsing. |
| `registry` | identifiers and descriptors. |
| `package`, `build`, `generator`, `acceleration`, `tool` | one contract each; concrete components below them. |
| `application` | planning and the build, sync, lock, graph, inspect, support, toolchain, benchmark, optimization, managed-tool and self-update services. |
| `cli` | options, commands, output. |

Concrete components live in `package/providers/`, `build/systems/`, `generator/generators/` and
`acceleration/caches/`, `toolchain/compilers/` and `tool/tools/`. None includes another. A tool is only a
program that `anpcx <name>` runs; no build looks at it. `tests/architecture.py` (run by CTest) enforces the
include rules.

## Components

A component is a type with a `consteval` descriptor and static functions. The operations it implements
are what it supports; traits declare what a function cannot show. CMake declares it once:

```cmake
anpcx_register_component(CATEGORY provider TYPE ConanProvider
    HEADER package/providers/conan/Conan.h TARGET anpcx_conan)
```

The registry is generated from these declarations into constant arrays. Duplicate or empty
identifiers and unregistered generator bindings fail the build. Declaration order is precedence
order. A new component needs its own directory, this declaration and one `add_subdirectory` line in its
family. A new build system also needs a fixture project in `tests/contract/`.

Generators know how to run their tool and read its log. What a build system calls them
(`Ninja`, `Unix Makefiles`) is in that system's descriptor.

A compiler component says how to recognise itself, by the macros it predefines, and how to compile and
link; GCC, Clang and Apple Clang share `toolchain/drivers/gnu/`. Only single files use them, and the
answer is cached under the anpcx cache until the compiler changes. The compiler cache wraps the compile
step only, so the object file stays beside the binary.

## Planning

`Resolve` selects the system and provider and rejects combinations that cannot work; `build`, `run`,
`test`, `plan`, `sync`, `lock` and `update` all start there, before anything is written.
`MakePlan` then finds the generator and compiler cache. Execution uses the plan and does not select again.

The generator is one of: a registered one that is installed, a name the user gave, or delegated to the
build system (a preset, `CMAKE_GENERATOR`). CMake and Meson choose their own compiler; anpcx resolves one
only for single files. An already configured `--build-dir` keeps its own generator. `anpcx plan` shows
the result.

`build` flow: plan → lock `.anpcx/lock` → prepare dependencies (skipped if unchanged) → configure if the
fingerprint changed → build → read statistics.

## Sharing between processes

All coordination is by advisory file locks, so it holds between independent anpcx processes:

| Lock | Held | Protects |
|---|---|---|
| `<cache>/use.lock` | shared by build, single file and `sync`; exclusive by `cache clean` | cached files being built from |
| `<cache>/{scripts,projects}/<id>.lease` | shared while `run` and `test` execute; tried exclusively by `cache clean`, which keeps what is held | a running program's files |
| `.anpcx/lock` | build, `sync`, `lock`, `update`, `clean`, `add`, `remove` | one project's state and manifest |
| `<cache>/envs/<key>.lock` | while filling an environment | one install per set of inputs |
| `$CONAN_HOME/anpcx.lock` | around each Conan run | Conan's cache, which is not safe for concurrent use |
| `<cache>/scripts/<id>/lock` | while building one single file | its conanfile, lockfile and binary |

Locks are taken in this order: `use.lock`, the entry's lease, then either `.anpcx/lock` → `envs/<key>.lock` →
`$CONAN_HOME/anpcx.lock`, or `scripts/<id>/lock` → `envs/<key>.lock` → `$CONAN_HOME/anpcx.lock`.
A lock that cannot be taken stops the command. The one exception is the shared `use.lock`: if it
cannot be opened, `cache clean` cannot take it either.

A published environment is never rewritten: a forced or repaired install goes into a new directory.
anpcx starts no threads; Ninja and Conan own the parallel work
([analysis](research/concurrency-analysis.md)).

A tool that anpcx started must not go on writing once the locks are free. On Linux and macOS tools inherit the
lock's descriptor, so a lock lasts until the last of them ends, even when anpcx is killed. On Windows tools run in a
job that the system ends together with anpcx. An install that was interrupted leaves a marker and starts over.

## Hosts

Linux, macOS and Windows. `platform/` keeps POSIX and Windows code apart, and the rest of the code calls only
its interface. Strings are UTF-8 everywhere; `platform/windows/` converts them for the wide Win32 functions, and a
manifest makes UTF-8 the code page of the C++ library and of `main`'s arguments (Windows 10 1903, cl and clang-cl builds). `toolchain/` has one directory per host for what the system's
own compiler needs: the selected Xcode on macOS, and Visual Studio and the SDK on Windows.
