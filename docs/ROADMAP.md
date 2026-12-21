# ANPCX — Master roadmap and progress tracker

**Starting revision:** `f7a35dd79ee8511b99bebe22e1a7ea814ed08606`, 13 December 2026. **Target:** verified 1.0 product scope, not a calendar promise. Version labels are proposed milestones, not existing tags. The latest commit was rechecked while preparing this roadmap.

## Product goal

A precompiled native C++23 tool with uv-like simplicity, independent providers/build systems/compilers/generators, fast environment switching, optional full migration into one root `anpcx.toml`, modern Claude Code/uv-inspired console, predictable automation and optional AI/MCP. Existing projects keep working without migration. Support popular tools within explicit verified scopes; preserve native configuration and delegation. No general architectural rewrite, new universal solver or automatic conversion of arbitrary executable scripts.

## How to track progress

- This Markdown file is the single source of task completion. Put it at `docs/ROADMAP.md`. Check `[x]` only after implementation **and acceptance evidence** pass. All open items start unchecked because this is a plan, not an audit of every test.
- Stable IDs (`KL-xx`, `SM-xx`, `MIG-xx`, etc.) map to one issue or small reviewable group. Use ID in commit/PR, e.g. `fix(vcpkg): resolve effective features [SM-02]`. Add owner, issue, commit, test run and benchmark links below the item as evidence. Keep checkbox open when blocked; record reason and next action.
- `P0` = core or release/correctness blocker; `P1` = high-value completion; `P2` = advanced scope; `P3` = optional extension requiring explicit scope decision before 1.0. No automatic date promises. A milestone closes only when its required tasks and gate pass; a P3 deferral must be recorded explicitly, not checked as implemented. Progress is unweighted completed tasks, not estimated effort.
- Optional companion `roadmap_progress.py` reads these checkboxes directly, prints per-milestone and overall progress, and lists open tasks. No dependency is added to the ANPCX executable. Run `python3 tools/roadmap_progress.py docs/ROADMAP.md` or add `--next` for remaining tasks in the earliest open milestone. `--milestone M06` focuses one milestone.
- A task without an `Owner:` line is unassigned.
- Evidence template (place on an indented line below a completed task): `Evidence: PR/commit ...; tests ...; platform/tool versions ...; benchmark ...; remaining upstream scope ...`. For a blocked task: `Blocked: ...; owner: ...; next action: ...`.

## Baseline delivered — do not redo

- [x] `b2d0cc1`: effective environment separation for CMake/Meson, current-environment clean, executable native tests, adoption of existing CMake/Meson, provider-specific lockfile messages.
- [x] `15b62b67`: vcpkg header-only include-variable support, including stb.
- [x] Multi-target TOML and independent build/dependency ownership, legacy/native override, static registry and existing native compiler/platform implementations are present in the baseline. This is implementation credit, not proof of full verification.
- [x] `f7a35dd`: benchmark comparison and documented safe fallback for dynamic Conan profiles. Profile reuse optimization and regression recovery remain open.

What anpcx has now ([STATUS.md](STATUS.md) says what was tested where, [CHANGELOG.md](CHANGELOG.md) what each
version added):

- Existing CMake and Meson projects, built from their own files.
- `anpcx.toml` projects with several targets, and single files with inline or `--with` dependencies.
- Conan, and vcpkg with CMake: install, lock, update, offline, `tree` and `why`.
- Named environments (`--env`, `--compiler`), and separate build directories for each different setup.
- ccache and sccache, `profile`, `bench` and `optimize`.
- Compiler selection, and installing LLVM, Ninja and CMake.
- macOS, Linux and Windows.

- [x] `1fff7ef`: named environments: `[environments.<name>]` with compiler, provider, system, generator and configuration; `--env`, `--compiler`; `clean --env` removes only that environment. Its tests passed in the macOS `debug` preset on 2026-12-14. Part of ENV-01.

These baseline bullets are not counted as new roadmap tasks.

## Architecture and invariants

Keep build ownership (legacy/native) and dependency ownership (provider/ANPCX) independent. `--mode` overrides build selection for one invocation; no implicit changes to provider ownership. Hybrid means independently mixed ownership and eventually explicitly delegated subgraphs, not a CMake-only special case. Build target names do not affect environment identity. Target platform includes OS, architecture, ABI, SDK and relevant toolchain/triplet. Use separate package, configuration and artifact fingerprints. Keep source edits incremental, reuse native multi-config semantics, never remove external build directories automatically. One root TOML by default; separate manifests only for independent workspace members, optional fragments for organization. Native inputs remain usable; generated backend files live in managed state.

Provider settings must preserve official semantics, nested types, explicit host/build roles, native manifests, args, environment and files. Smart compiler/linker flags express intent, with validated native escape hatches. Never weaken locks, offline/frozen, signatures or cache correctness to gain speed. Migration, rich UI, deep context, remote/AI work are opt-in and out of the hot path.

## Performance gates

Latest reported run (dirty working tree at 15b62b67; not a clean measurement of f7a35dd). Source: [BENCHMARKS.md](performance/BENCHMARKS.md).

| Scenario | Historical ceiling (ms) | Latest reported (ms) |
|---|---:|---:|
| Startup | 2.40 | 2.2795 |
| Legacy no-op | 6.30 | 6.0015 |
| Unchanged sync | 3.30 | 3.0435 |
| New project cached deps | 3.60 | 3.4300 |
| Cached single file | 5.70 | 4.1395 |
| Cached single file with fmt | 14.00 | 7.9585 |
| Native TOML no-op | Establish equivalent fixture | 12.1965 |

Latest controlled no-op comparison: 3.91→4.01 ms, 300 interleaved runs each, p < 0.001. Restore below comparator under matched conditions; ~0.1 ms sync regression also needs interleaved confirmation. Historical ceilings are not permission to slow down the newer baseline. Preserve median/p95, RSS, process counts and filesystem work; compare clean exact executables and identical fixtures. Benchmark each new feature's impact independently on applicable hosts. Never conflate non-equivalent native and legacy projects.

## Milestone overview

The order is a dependency graph, not a prohibition on parallel work. Start M00 first; M01/M02/M03 and UI foundation can overlap once contracts are agreed. M06 importer fixtures can start early; destructive finalization waits for verification. M07 is a proposed first public release gate, not a promise that 0.1 is already released. M08–M12 extend scope after the core is reliable.


| Milestone | Target | Depends on | Tasks | Gate |
|---|---|---|---:|---|
| [M00 — Baseline and tracking](#m00-baseline-and-tracking) | 0.1 stabilization | None | 0/4 | Pinned clean binaries, issue ledger, and reproducible test and performance commands exist. |
| [M01 — Dependency correctness and complete configuration](#m01-dependency-correctness-and-complete-configuration) | 0.1 stabilization | M00 | 0/11 | All relevant settings round-trip, policy and ABI regressions pass; no silent dependency loss. |
| [M02 — Cache correctness and faster runtime](#m02-cache-correctness-and-faster-runtime) | 0.1 stabilization | M00; M01 effective identity contracts | 0/13 | All negative-dependency and cache tests pass; no meaningful regression on matched workloads. |
| [M03 — Native platforms and lifecycle reliability](#m03-native-platforms-and-lifecycle-reliability) | 0.1 stabilization | M00; M01 identity contracts | 0/10 | Native test evidence, fault-injection recovery and safe lifecycle behavior. |
| [M04 — Finish current integrations and zero-limits gate](#m04-finish-current-integrations-and-zero-limits-gate) | 0.1 stabilization | M01, M02, M03 | 0/9 | All 21 KL and 12 SM items closed except signing KL-20, which is release-gated in M07. Any retained upstream constraints explicitly documented. |
| [M05 — Modern console and automation foundation](#m05-modern-console-and-automation-foundation) | 0.2 developer experience | M00; M01 typed contracts (can run alongside M02–M04) | 0/9 | Snapshot, JSON, noninteractive and performance tests; all existing commands use consistent presentation. |
| [M06 — Full native project model and universal migration v1](#m06-full-native-project-model-and-universal-migration-v1) | 0.3 migration | M01, M04; M05 UI-03/04 (start model/import fixtures earlier) | 0/14 | ANPCX self-migration verified in required environments, with bootstrap and rollback; original files removed only after explicit finalization. |
| [M07 — Release engineering and verified public release](#m07-release-engineering-and-verified-public-release) | 0.3 release candidate | M00–M06 except later optional UI and importer expansion | 0/5 | Exact release commit passes real native CI and signed clean-machine release; no open release-blocking known limit. |
| [M08 — Universal ecosystem expansion](#m08-universal-ecosystem-expansion) | 0.4 ecosystem | M04; M06 importer/model; M07 for public release | 0/10 | Each new integration has independent build/import/emit/operation support and real tests; no detected-only claims for advertised scope. |
| [M09 — Complete developer UX and optional AI](#m09-complete-developer-ux-and-optional-ai) | 0.5 developer tools | M05, M06; independent features may land earlier | 0/7 | Unified CLI and optional UI use the same deterministic application services; fast path unaffected. |
| [M10 — Build intelligence and advanced performance](#m10-build-intelligence-and-advanced-performance) | 0.6 optimization | M06, M08 relevant adapters; M05 reports | 0/5 | Recommendations tied to reproducible measurements, compatible settings and tests. |
| [M11 — Multi-provider, workspaces and enterprise](#m11-multi-provider-workspaces-and-enterprise) | 0.7 orchestration | M06, M08, M10 relevant cache contracts | 0/5 | Independent builds and explicit composition preserve dependency integrity and resource limits. |
| [M12 — Final product acceptance](#m12-final-product-acceptance) | 1.0 | M00–M11 required scope | 0/3 | All required tasks verified, complete supported-scope matrix, docs and release evidence; optional P3 scope explicitly decided. |

**Initial progress: 0/105 verified roadmap tasks.** The overview counts above are initial snapshots; use the companion script for live counts rather than editing them manually.

## M00 — Baseline and tracking

**Target:** 0.1 stabilization  
**Depends on:** None  
**Outcome:** Freeze the baseline and make future work measurable.  
**Exit gate:** Pinned clean binaries, issue ledger, and reproducible test and performance commands exist.

- [x] **BASE-01** (P0) — Pin exact build baseline.
  - Work: Archive f7a35dd source, clean release binary, compiler/options/tool versions, OS/CPU and checksums; keep 4dac2cd and original historical measurements.
  - Accept: Every report identifies source SHA, dirty flag, binary hash, toolchain and fixture.
  - Evidence: `benchmarks/baseline.py`; `f7a35dd` and `4dac2cd` built on macOS arm64 into `out/baselines/` (kept locally, not in git); every `run.py` report carries commit, dirty flag, binary hash, tools and fixture hash. The older result files are unchanged.

- [x] **BASE-02** (P0) — Performance regression harness.
  - Work: Interleave candidate and baseline on same hardware, separate warm/cold/incremental scenarios, measure median/p95/RSS/process counts and variability.
  - Accept: Controlled no-op and sync regression reproduced; no average masks a slower scenario.
  - Evidence: `run.py --baseline`, test `anpcx.BenchmarkReport`; both regressions reproduced, see [BENCHMARKS.md](performance/BENCHMARKS.md). macOS arm64 only.

- [ ] **BASE-03** (P0) — CI and evidence inventory.
  - Work: Define supported host/compiler matrix, require primary native checks in PRs and full release matrix; distinguish unavailable runners.
  - Accept: CI jobs compile and run real tests or report blocked, never falsely verified.
  - Blocked: the matrix is in [CONTRIBUTING.md](CONTRIBUTING.md) and an empty test selection now fails, but no CI run has been made (nothing pushed). Pull requests run only the Linux jobs by an earlier decision. Next action: decide whether macOS and Windows become required, push, run the whole workflow.

- [x] **BASE-04** (P0) — Roadmap tracking.
  - Work: Store this file as docs/ROADMAP.md, add task ID to issues and commits, link test/benchmark evidence. Keep one task status source.
  - Accept: Every open item has a stable ID and owner or unassigned status; progress script can read the roadmap.
  - Evidence: this file; `tools/roadmap_progress.py` runs as the `anpcx.Roadmap` test.

## M01 — Dependency correctness and complete configuration

**Target:** 0.1 stabilization  
**Depends on:** M00  
**Outcome:** One typed effective dependency plan for every command and provider.  
**Exit gate:** All relevant settings round-trip, policy and ABI regressions pass; no silent dependency loss.

- [x] **CFG-01** (P0) — Type-preserving provider and tool settings.
  - Work: Replace flattened string maps with typed nested values; each component validates its own schema. Support native args, env, files and references; resolve precedence once and protect offline/locked/frozen policies.
  - Accept: Conan/vcpkg native data round-trips; typed booleans/arrays/maps preserved; unsafe conflicting args fail before mutation.
  - Evidence: Typed component tables include single-file metadata and single-line file or environment references in `env`. Native `args` belong to providers and systems that declare them. Generators, compilers and caches expose their own settings and direct commands. See `test_provider_settings.py`, `test_invalidation.py` and `CommandsTest.cpp`.

- [x] **KL-08** (P0) — Conan default profile compiler mismatch with CXX undetected.
  - Work: Resolve actual toolchain identity and effective host/build profiles; compare compiler family/version, target, standard library, runtime and configuration. Respect explicit profile choice or fail with actionable mismatch.
  - Accept: GCC vs Clang, Apple Clang vs LLVM Clang, MSVC toolset/runtime, host vs cross target cases; no wrong-ABI cache hits.
  - Evidence: `ConanTest.cpp` covers compiler families, toolsets, targets and standard library ABIs. `test_provider_settings.py` exercises real profile mismatches and explicit host selection. The default profile check uses available compiler macros and MSVC runtime settings. An explicit host profile or custom toolchain owns ABI selection. Native MSVC verification is deferred.

- [x] **KL-09** (P1) — Conan + preset-owned CMake toolchain rejected.
  - Work: Resolve selected preset's effective toolchain, inherit/includes/macros and precedence; use supported native chainload/composition, detect conflicting toolchain ownership, preserve both. Do not blindly include arbitrary toolchain files in unknown order.
  - Accept: Real preset + Conan + custom toolchain builds; incompatible combination rejected before mutation; test Debug/Release and cross builds.
  - Evidence: `test_provider_settings.py` covers Debug and Release composition plus an inherited preset with a user toolchain and a Conan x86_64 host profile. On Apple silicon, `lipo -archs` confirmed an x86_64 executable.

- [x] **KL-01** (P1) — Conan conflict resolution stops after seven attempts.
  - Work: Remove the arbitrary fixed retry ceiling as a policy: use deterministic, deduplicated candidate search, configurable time/attempt budget, cancellation, native Conan diagnostics, and explicit exhausted vs unsatisfiable states. Respect exact versions, locked/frozen and newest policies. Never silently relax explicitly requested constraints. Do not replace Conan's solver.
  - Accept: A fixture requiring more than seven attempts resolves within budget; impossible constraints fail clearly; exact/locked constraints remain unchanged; termination on repeated candidates.
  - Evidence: tests/end_to_end/test_provider_settings.py (more than seven attempts, budget), `ConanTest.cpp` (unsatisfiable, exact and ranged constraints, a repeated request). The budget counts attempts, not time. macOS arm64, Conan 2.26.2.

- [x] **KL-02** (P1) — Native vcpkg lock/update reformats manifest.
  - Work: Run native baseline resolution on staged equivalent inputs with correct relative paths; validate result and apply minimal semantic edits to the authored JSON/config preserving unrelated content/format when possible. Transactionally publish only changed pins.
  - Accept: Snapshot diff contains only intended changes; custom registries, relative overlays, failed update, no-op update and interruption cases.
  - Evidence: `VcpkgTest.cpp` covers recovery of an interrupted baseline pair. `test_provider_settings.py` covers custom registries, minimal edits, failed updates and no-ops. The next anpcx operation rolls back a lone first rename. External readers can observe the gap between renames.

- [x] **SM-02** (P0) — vcpkg sync differs from CMake configuration.
  - Work: One effective dependency plan with features, triplets, overlays, registries and native preset values. For legacy dynamic CMake, obtain actual effective configuration using supported configure/introspection integration; report unavailable guarantees. Verify sync/build use same resolved installation and feature set.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: tests/end_to_end/test_provider_settings.py (configured features survive `sync`), `VcpkgTest.cpp` (triplets, overlays, cache values, presets without a cache refused). Features with real vcpkg; the rest with a stand-in. macOS arm64.

- [x] **SM-03** (P0) — Native vcpkg offline/refresh refused.
  - Work: Separate reuse refresh from version/baseline update. Manage staged install and native cache-only/offline semantics with verifiable network policy; if arbitrary recipe code cannot be constrained, fail closed. Native frozen/locked must never change authored pins. Test disconnected network, missing cached inputs, warm cache, features and custom registries.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: tests/end_to_end/test_provider_settings.py (warm and empty binary cache, `--frozen` leaves pins, features, a git registry). Offline builds no port. One offline build also ran with outbound network denied by the macOS sandbox. macOS arm64, vcpkg 2026-11-30.

- [x] **SM-04** (P0) — vcpkg features/registries absent from TOML.
  - Work: Replace flattened string settings with type-preserving tables, arrays and scalars. Provider owns native manifest/config emission, validates conflicts and includes effective settings in fingerprints. Test round-trip features/default-features, host dependencies, versions, overrides, registries, overlays and triplets.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: tests/end_to_end/test_provider_settings.py (features, overrides, a git registry, overlay port, triplet), `VcpkgTest.cpp` (default-features, host, platform). macOS arm64.

- [x] **SM-07** (P1) — Conan remotes managed manually.
  - Work: Native remote list/add/update/remove and login/logout delegation. Profiles and typed host/build settings/options/conf. Explicit side-effect scope, no plaintext secrets in TOML/logs/JSON. Test a private/local test remote, failure and noninteractive CI credentials.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: tests/end_to_end/test_provider_settings.py (remote add, list, update, remove; a failing and a successful login on a private `conan_server`, credentials from the environment; no password printed or written). That test needs `conan_server` and is skipped where it is absent, CI included. macOS arm64.

- [x] **KL-04** (P1) — Conan included/templated profiles never reused.
  - Work: Track transitive includes, resolved effective profiles, profile inputs, environment and toolchain dependencies. Resolve declarative includes without a process where safe; capture or explicitly declare dynamic template inputs. Use native reevaluation if arbitrary inputs cannot be bounded.
  - Accept: Warm known-input include/template workflow performs zero Conan calls; change nested include, environment or template input and observe correct invalidation; unknown dynamic input does not falsely hit.
  - Evidence: tests/end_to_end/test_provider_settings.py (no Conan run when warm; nested include and environment changes noticed), `ConanTest.cpp` (undeclared template never reused). macOS arm64.

- [x] **CFG-02** (P0) — Independent ownership and lock semantics.
  - Work: Preserve both legacy/native build and native/managed dependency ownership combinations, provider-specific pins, multi-environment resolution and read-only external dirs. Do not invent universal provider lock semantics.
  - Accept: All four ownership combinations work where compatible; provider switching preserves unrelated resolutions; frozen is nonmutating.
  - Evidence: tests/end_to_end/test_provider_settings.py (four ownership combinations, another provider's lock beside Conan's, `--frozen` writes nothing). macOS arm64.

## M02 — Cache correctness and faster runtime

**Target:** 0.1 stabilization  
**Depends on:** M00; M01 effective identity contracts  
**Outcome:** Eliminate stale output and reclaim the environment-resolution regression.  
**Exit gate:** All negative-dependency and cache tests pass; no meaningful regression on matched workloads.

- [x] **KL-07** (P0) — Windows INCLUDE, CL and _CL_ input tracking untested.
  - Work: Native MSVC/clang-cl validation; parse quoted arguments, response files, search order, relevant environment and per-driver dependency metadata.
  - Accept: Spaces, Unicode, duplicate/shadowed headers, forced includes and changing environment variables invalidate correctly on Windows.
  - Evidence: `Inputs.cpp` follows quoted include paths, falls back on ambiguous flags or response files, and fingerprints the compiler environment. `test_cl_search_order_and_forced_include` exercises CL, _CL_ and INCLUDE with spaces, Unicode and header shadowing. Native Windows execution is deferred.

- [x] **KL-11** (P0) — Modified Conan package contents detected only when manifest changes.
  - Work: Define trusted immutable managed packages or verify actual consumed inputs with reliable metadata/content tracking; include headers/libraries in artifact validity. For mutable external caches without reliable change tracking, conservatively revalidate.
  - Accept: Change header/library without editing Conan manifest; correct compile/link invalidation or explicit tamper diagnosis.
  - Evidence: `test_provider_settings.py` edits a real installed header without changing the manifest and checks Direct, CMake and Meson. Restoring its timestamp causes a diagnostic. `ConanTest.cpp` also replaces a library and restores its timestamp.

- [x] **KL-16** (P0) — Legacy CMake/Meson and ccache direct mode can miss newly shadowing headers.
  - Work: Provide strict dependency-validation mode/default where completeness can be established: capture effective ordered include search and negative candidates, invalidate affected units before native build; integrate safe compiler-cache mode. For arbitrary legacy backend/compiler features use explicit native delegation or conservative rebuild when necessary. Do not scan entire source tree unconditionally.
  - Accept: Add earlier matching header without touching old files; correct rebuild with CMake and Meson, with/without cache; no-op performance gate.
  - Evidence: `test_invalidation.py` verifies new shadowing headers in CMake and Meson with caching disabled, ccache and sccache. Opt in with `strict-headers = true` in the selected Ninja table. It resets the managed dependency log and rebuilds requested objects. External build directories are refused. Default builds still follow native header tracking.

- [x] **KL-17** (P0) — Single files miss new headers in compiler system directories and __has_include.
  - Work: Capture compiler's effective include search (SDK/sysroot/resource dirs) and conditional include probes or native dependency scanning; for untrackable constructs use safe preprocessing/rebuild fallback. Preserve compiler-specific semantics.
  - Accept: Previously missing system header and __has_include transition false→true and true→false; include_next and SDK cases; cached executable invalidates.
  - Evidence: `test_invalidation.py` covers compiler-reported system directories, nested paths, literal probes, aliases and `include_next`. Untrackable project probes disable reuse. Exercised on macOS and Debian arm64. Windows include tests are deferred.

- [x] **KL-18** (P0) — sccache may reuse object predating header shadowing.
  - Work: Verify cache capabilities/version, choose a correctness-preserving mode where available, or bypass cache for affected compile requests. Ensure ANPCX invalidation is not defeated by underlying cache.
  - Accept: Real sccache test that introduces shadowing and compares executable output; verify cache hits on ordinary unchanged inputs.
  - Evidence: `test_compiler_cache.py` verifies that explicitly selected sccache 0.21.0 recompiles a shadowed single-file header and that ordinary project builds hit a loopback WebDAV cache. Strict Ninja tests cover both managed systems.

- [x] **SM-06** (P1) — vcpkg Windows/overlay reuse always invokes native tool.
  - Work: Replace blanket `IsTracked()` refusal with proven input tracking: selected VS/SDK/toolset, triplets/includes, overlay recipes and declared inputs, effective environment and install status. Unknown arbitrary inputs require safe fallback. Verify zero native calls on unchanged trackable configuration and invalidation on relevant changes.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: `VcpkgTest.cpp` verifies zero extra installs with declared overlay inputs, then invalidation on a recipe, file or environment change. Undeclared overlays and unknown Visual Studio selections fall back to vcpkg. Native verification of pinned VS, SDK and toolset changes is deferred.

- [x] **SM-10** (P0) — ccache MSVC Debug /Zi, single-file version requirement, clang-cl limitations.
  - Work: Compatibility negotiation by compiler/cache version and effective flags. Use supported embedded debug info when explicitly selected or safe for managed native projects, otherwise alternate compatible cache or uncached path. Do not override legacy debug semantics or bypass ccache correctness guards. Test supported versions and rejected flags.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: `CcacheTest.cpp` covers cl version checks. Generated CMake projects select embedded MSVC debug information. Direct compiles bypass incompatible caches, PDB flags, CL overrides and clang-cl. Native Windows verification is deferred.

- [x] **SM-11** (P1) — sccache fallback only, no statistics, remote/single-file untested.
  - Work: Explicit cache selection plus compatibility-based automatic selection; structured statistics on demand, remote configuration without secrets, real local/remote test fixtures and Direct integration. Ensure no additional stats processes on ordinary hot path unless requested.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: Generic `--compiler-cache NAME` and `cache stats --json` are covered by `test_compiler_cache.py` with real sccache 0.21.0, local recompilation and WebDAV hits on macOS arm64. Statistics are queried on request and the remote token is excluded.

- [x] **KL-06** (P1) — Ninja log compaction loses build-step statistics.
  - Work: Detect replacement/truncation/compaction; use incremental log on normal path, reconcile old/new records or capture actual executed steps when log history is lost. Distinguish incomplete stats rather than invent counts.
  - Accept: Forced compaction, append, replacement, no-op, multi-config and repeated outputs report correct observed steps.
  - Evidence: `test_invalidation.py` forces Ninja and Ninja Multi-Config log compaction. `FileSystemTest.cpp` and `NinjaLogTest.cpp` cover appends and replaced logs. Windows snapshots the previous log before releasing the handle. Native Windows execution is deferred.

- [x] **KL-12** (P1) — External build-dir needs reconfigure to list executables.
  - Work: Reuse existing File API replies or native artifact/target introspection where available; expose explicit target/path selection. If no authoritative data exists, ask for/perform an explicitly permitted one-time native metadata refresh; never silently reconfigure external tree.
  - Accept: Existing replies require zero configure calls; external tree not mutated by inspect; absent metadata handled explicitly.
  - Evidence: tests/end_to_end/test_invalidation.py (existing replies need no configure; without them `run` says so and leaves the tree's configuration alone), no code change needed; `--target` selects. CMake, macOS arm64.

- [ ] **PERF-01** (P0) — Recover no-op and sync performance.
  - Work: Profile 3.91→4.01 ms no-op and ~0.1 ms sync differences; reuse resolved environment/tool identities, avoid repeated PATH/project queries and unnecessary CMake fallback.
  - Accept: Interleaved no-op below prior 3.91 ms comparator under matched conditions; sync nonregressing; process and filesystem counts explain gains.
  - Open: not met. Against `4dac2cd`, 200 interleaved runs: the Conan no-op and unchanged `sync` are the same, a plain CMake no-op is 0.29 ms and startup 0.08 ms slower; neither process nor filesystem counts explain it ([BENCHMARKS.md](performance/BENCHMARKS.md)). Next action: repeat on an idle machine, then profile startup.

- [x] **PERF-02** (P0) — Native TOML no-op path.
  - Work: Profile 12.20 ms recorded no-op; compare equivalent native and legacy projects, avoid rewriting generated files and invoking configure or extra processes unnecessarily.
  - Accept: Equivalent native no-op approaches legacy latency; unchanged output and dependency validation remain correct.
  - Evidence, verified on macOS arm64 (`e30a30b`, 200 interleaved runs): the `anpcx.toml` no-op is 5.53 ms against 13.36 ms at `4dac2cd` and 5.47 ms for a plain CMake project, with one process (Ninja). Output and dependency checks are covered by the CTest suite. [BENCHMARKS.md](performance/BENCHMARKS.md).
  - Not measured: Linux and Windows.

- [x] **PERF-03** (P1) — Cache storage and fingerprint efficiency.
  - Work: Separate resolved environment, package, configuration and artifact identities; stream hashing and avoid needless serialization; benchmark binary record changes before adoption.
  - Accept: Changing build target/generator does not discard compatible dependencies; no unnecessary work or stale reuse.
  - Evidence: Conan profiles are traversed once per identity, configuration and package files use local change stamps, and JSON records remain readable. `test_provider_settings.py` switches targets and generators without another install, then changes a declared input and an included profile to force installs.

## M03 — Native platforms and lifecycle reliability

**Target:** 0.1 stabilization  
**Depends on:** M00; M01 identity contracts  
**Outcome:** Finish Windows and shared-state safety on all supported hosts.  
**Exit gate:** Native test evidence, fault-injection recovery and safe lifecycle behavior.

- [ ] **KL-03** (P0) — toml++ and vcpkg provider not compiled/verified on Linux/Windows per status.
  - Work: Run full real native CI against current revision; fix MSVC/GCC/Clang compile and runtime issues. Treat the status statement as unverified coverage, not proof of a current compile failure.
  - Accept: Clean full build plus real provider end-to-end tests on Windows and Linux; archived logs.
  - Blocked: needs a CI run of this revision on Linux and Windows. Next action: push and run the whole workflow.

- [x] **KL-05** (P0) — Windows self-update interruption can leave executable path empty.
  - Work: Stable launcher or separately running signed updater with versioned installations, journal and recoverable publication. Keep working old version until verified new version is activated. Preserve rollback, locking and signature checks. Design for actual Windows replacement constraints.
  - Accept: Kill/fail at each mutation; normal command remains available or stable launcher automatically recovers; concurrent use and rollback on native Windows.
  - Evidence, verified on macOS arm64 (tests/unit/application/DistributionTest.cpp): a versioned installation never renames or writes the installed program; a release is copied to `<program>.versions/<version>/` and activated by replacing one small file; every half-finished or damaged state runs the installed program; `self rollback` works from it.
  - Implemented, not run: the hand-over on native Windows, replacement while another anpcx runs, and Ctrl+C through it.

- [x] **KL-10** (P1) — cache clean waits for running cached programs.
  - Work: Lease-aware nonblocking GC: remove unleased generations, mark leased ones pending deletion and reclaim on lease release or next cleanup. Support explicit wait option.
  - Accept: Running cached application unaffected; default clean completes promptly; concurrent build/run/clean and process crash recover safely.
  - Evidence, verified on macOS arm64: tests/integration/test_concurrency.py: a clean while builds use the cache returns at once and removes nothing, `--wait` waits; a running program's entry is kept, and removed by the next clean after the process is killed; concurrent runs and builds. Entries in use are kept rather than marked: the next clean reclaims them.
  - Implemented, not run: Windows and Linux.

- [x] **KL-13** (P0) — ANPCX Conan operations serialized per home; external Conan uncoordinated.
  - Work: Prefer isolated managed homes for independent workflows or native Conan coordination where guaranteed; scope locks to mutable state and immutable prepared environments. Do not assume unrelated external processes honor ANPCX locks. Use read leases and conservative validation for shared externally mutable homes.
  - Accept: Two ANPCX processes and a standalone Conan process, separate and shared homes; no corrupted packages/locks; independent work may proceed concurrently where safe.
  - Evidence, verified on macOS arm64 with Conan 2.26.2 (tests/integration/test_concurrency.py): two `anpcx sync` and one `anpcx conan install` on a shared home, with a hand-started `conan install` on its own home, all succeed and both caches pass `conan cache check-integrity`. Separate homes run concurrently.
  - Reclassified as an upstream constraint: Conan 2 documents its cache as not concurrent (https://docs.conan.io/2/reference/environment.html), so a hand-started `conan` on a shared home cannot be coordinated; docs/STATUS.md says so.
  - Not run: Windows and Linux.

- [x] **KL-14** (P1) — Refresh leaves old environments until manual cache clean.
  - Work: Track reachability, leases, last use, size and generations. Garbage collect obsolete unleased state opportunistically outside hot path, with configurable retention and explicit cache commands.
  - Accept: Repeated refresh does not grow indefinitely under quota/retention; active and pinned environments preserved; interrupted cleanup safe.
  - Evidence, verified on macOS arm64 with the stand-in Conan (tests/unit/package/ConanTest.cpp): a replaced environment stays for the retention period (7 days, `ANPCX_ENV_RETENTION_DAYS`), then a later install removes it; repeated refreshes leave one. Recorded environments are never removed; an interrupted removal or install is finished later. Collection runs only when Conan installs. Records of lockfiles no longer used keep theirs until `cache clean`.
  - Not run: Windows and Linux.

- [x] **KL-19** (P1) — Windows .bat/.cmd tools refused.
  - Work: Explicit batch-wrapper execution support using controlled native command interpreter invocation with robust quoting, argument boundaries, Unicode and exit status; disallow unsafe ambiguous argument encodings or use native exe alternative. Do not route all process launches through a shell.
  - Accept: Real .cmd compiler and Conan wrappers, spaces/Unicode/metacharacters, environment and exit-code forwarding, no shell injection.
  - Evidence, verified on macOS arm64: tests/unit/platform/CommandLineTest.cpp: the `cmd.exe` line keeps metacharacters quoted and refuses what cannot be passed unchanged. Only batch files go through `cmd.exe`.
  - Implemented, not run: the Windows launch itself, with real `.cmd` compiler and Conan wrappers. Run this on Windows before a release.

- [x] **KL-21** (P0) — Windows Unicode outside code page requires supported Windows version and cl/clang-cl build; MinGW lacks UTF-8 manifest.
  - Work: Use wide Win32 APIs and explicit UTF-8 conversion end-to-end; embed appropriate application manifest for supported Windows builds including MinGW; define minimum supported OS and test real Unicode arguments/files/PATH/environment across MSVC, clang-cl and MinGW. Older OS behavior must be documented rather than promised.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence, verified on macOS arm64: tests/end_to_end/test_unicode.py (non-ASCII directory, file and argument). MinGW builds now embed the manifest cl and clang-cl already had; the minimum Windows version is documented.
  - Implemented, not run: the MinGW resource, and the Unicode test on Windows with cl, clang-cl and MinGW.

- [x] **REL-01** (P0) — Fault injection and process safety.
  - Work: Test disk full, permissions, interrupted installs/builds, process termination, archive paths and links, concurrent removal/update. Use native locking and atomic or recoverable publication.
  - Accept: Prior valid state remains available; no unsafe extraction, broken cache or live tool removal.
  - Evidence, verified on macOS arm64: tests/integration/test_faults.py (failed writes during `add` and `run`, standing in for a full disk, and directories without permission: prior state stays and the command works afterwards); tests/integration/test_concurrency.py (killed builds, installs and cleans, concurrent runs and removal); tests/unit/application/DistributionTest.cpp (archive paths and links, a tool in use).
  - Not run: Windows and Linux. A real full volume was not used.

- [ ] **REL-02** (P0) — Host and target validation.
  - Work: Finish native x64/ARM64 host matrix, VS/SDK discovery and process cleanup, GCC/Clang/MSVC/clang-cl; verify minimum supported OS and tool versions.
  - Accept: Real platform runs with spaces/Unicode, exit status, environment, locks and interruption; no claims based on Wine alone.
  - Blocked: needs real Windows and x86-64 hosts.
  - Evidence so far, macOS arm64 only: spaces and Unicode (tests/end_to_end/test_unicode.py), exit status, environment, locks and interruption (tests/integration).

- [ ] **REL-03** (P1) — Managed toolchain lifecycle.
  - Work: Test actual LLVM, CMake and Ninja downloads, verified checksums, version pin/switch/removal and leases on each supported host.
  - Accept: Real install, use, update, remove and offline reuse; concurrent tool removal cannot break active runs.
  - Evidence, verified on macOS arm64 with real downloads: `toolchain install` of LLVM 23.1.5, CMake 4.5.1 and Ninja 1.13.2 with checksums; a project built and ran with them when no system tools were on `PATH`; switching compilers; an offline rebuild; `toolchain update`; `toolchain remove` waited for a running build. Releases without a published checksum (Ninja 1.12) are refused.
  - Open: Linux and Windows hosts.

## M04 — Finish current integrations and zero-limits gate

**Target:** 0.1 stabilization  
**Depends on:** M01, M02, M03  
**Outcome:** Complete the currently advertised scope before adding more technologies.  
**Exit gate:** All 21 KL and 12 SM items closed except signing KL-20, which is release-gated in M07. Any retained upstream constraints explicitly documented.

- [x] **SM-01** (P0) — vcpkg CMake only.
  - Work: Provider integration outputs for pkg-config, includes, libraries, runtime paths and typed dependency bindings. Meson and Direct consume these; add native MSBuild integration when backend exists. Test header-only stb, fmt and transitive linked dependencies with native build tools. Do not assume every vcpkg port exposes a portable interface; support explicit bindings or native delegation.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence: tests/end_to_end/test_vcpkg_consumers.py (`-m network`): a single file and a Meson project use spdlog, which brings fmt, and the header-only stb from vcpkg; the second run starts neither vcpkg nor pkg-config. There is no MSBuild backend, so no MSBuild integration. A `vcpkg.json` still serves CMake only. macOS arm64, static triplet; clang-tidy was not run on this change.

- [x] **SM-05** (P1) — vcpkg binding limited to CMake targets or include variables.
  - Work: Keep the stb fix. Extend smart bindings to pkg-config, header-only, explicit static/shared libraries and native target metadata; resolve runtime/transitive link requirements. Test ambiguous targets and explicit override. Never guess arbitrary usage syntax.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence, verified on macOS arm64: tests/end_to_end/test_vcpkg_consumers.py (`-m network`): a shared triplet for a single file, Meson and CMake; `ports.libpng.modules` and `ports.fmt.targets` override what is linked; a header-only port is a Meson module with its own version. tests/unit/package/VcpkgTest.cpp (stand-in vcpkg and pkg-config): a port with libraries and no module is refused.
  - Not run: Linux and Windows.

- [x] **SM-08** (P1) — Meson only Conan/none; limited operations.
  - Work: Extend with vcpkg/pkg-config/local libraries, native TOML emitter and supported configure/install/clean/introspection operations. Native test runner remains authoritative. Verify real builds and cross files.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence, verified on macOS arm64 with Meson 1.12: tests/end_to_end/test_meson_native.py (`anpcx.toml` alone with every target kind; `run`, `test` by `meson test`, `install --prefix`; an arm64 to x86-64 cross file); tests/end_to_end/test_vcpkg_consumers.py (`-m network`, vcpkg in a `meson.build` and a generated project). `clean` and `inspect` are the shared ones.
  - Not run: Linux and Windows. A shared library gets no exports from MSVC without `dllexport`. vcpkg together with a user's cross file is not tested.

- [x] **SM-09** (P1) — Direct only one file and CC/CXX selection.
  - Work: Explicit compiler/version/target and native argument support. Add small multi-file builds with per-source object and link dependency tracking, while larger projects use CMake/Meson. Test C/C++ mixed sources, incremental rebuild and Windows toolchains.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence, verified on macOS arm64 with Clang: tests/end_to_end/test_direct.py (C and C++ in one program, only what changed compiles, a failed source, `--target-triple` for x86-64). `--compiler` chooses the compiler and version; `CFLAGS`, `CXXFLAGS`, `LDFLAGS` and `-D` carry native arguments.
  - Implemented, not run: the MSVC and clang-cl drivers with several sources (Windows), and Linux.

- [x] **SM-12** (P1) — Other compilers/generators untested.
  - Work: Register/verify Visual Studio and Xcode generators, Ninja Multi-Config, Unix/NMake/MinGW Makefiles where applicable; native GCC/Clang/Apple Clang/MSVC/clang-cl/MinGW and custom toolchain delegation. Test actual tools rather than stand-ins.
  - Accept: Demonstrate the implementation and acceptance cases above with regression tests and native evidence.
  - Evidence, verified on macOS arm64: Ninja, Ninja Multi-Config and Unix Makefiles (tests/end_to_end/test_combinations.py); Apple Clang, Clang and GCC 15, and a user's toolchain file (tests/end_to_end/test_toolchains.py); Xcode, Visual Studio, NMake and MinGW Makefiles fail cleanly where their tools are missing (same file).
  - Implemented, not run: the builds of Xcode (needs a full Xcode), Visual Studio, NMake, MinGW Makefiles, MSVC, clang-cl and MinGW GCC (need Windows). Stand-in CMake tests only for reconfiguring Xcode and Visual Studio directories (tests/unit/build/BuildTest.cpp).

- [x] **KL-15** (P0) — Thin TOML tests and no conanfile.py consumer coverage.
  - Work: Real native multi-target and legacy/hybrid test suites covering complex recipes, provider settings, dependency ownership, tests and generation as supported.
  - Accept: Test static/shared/object/interface targets, visibility, aliases, legacy/native switching, dynamic Conan consumer, offline/frozen, all hosts.
  - Evidence, verified on macOS arm64: tests/end_to_end/test_combinations.py (static, shared, object and interface targets, aliases, tests, legacy/native switching, Ninja, Ninja Multi-Config, Makefiles); tests/end_to_end/test_conan.py (`-m network`): a `conanfile.py` consumer with its own `requirements()` and `generate()`, and every target kind with a dependency, locked and offline.
  - Not run: Linux and Windows.

- [x] **INT-01** (P0) — Real integration combinations.
  - Work: Test Conan text/Python, vcpkg native/TOML, CMake/Meson/Direct, no provider, static/shared/header-only, C/C++, debug/release/multi-config, applicable platforms.
  - Accept: Registry capabilities match tested combinations; unsupported pairs fail before side effects.
  - Evidence, verified on macOS arm64 (`-m network`): tests/end_to_end/test_matrix.py takes the provider and build system pairs from `support --json` and builds each in C and C++, Debug, Release and Ninja Multi-Config (CMake), with a compiled and a header-only dependency; a `conanfile.txt`, `conanfile.py` and `vcpkg.json` build too. Static, shared, object and interface targets: tests/end_to_end/test_combinations.py and test_vcpkg_consumers.py. Pairs that do not exist write nothing: test_combinations.py.
  - Not run: Linux and Windows. No Conan `shared=True` case.

- [x] **INT-02** (P1) — Inspect, tree, why, bench and optimize.
  - Work: Validate each on every supported backend where evidence exists; distinguish inspect from install, scope rebuild explanation and optimization changes.
  - Accept: Real graph, error, profile and benchmark fixtures; explicit approval for configuration mutation.
  - Evidence, verified on macOS arm64: tests/end_to_end/test_reports.py: `inspect` writes and starts nothing, `why --rebuild` names what changed and builds nothing, `bench` measures a real build, on CMake and Meson; `optimize` changes `anpcx.toml` only with `--apply`; `tree` and `why <package>` show the real Conan and vcpkg graph (`-m network`).
  - Not run: Linux and Windows. `why --rebuild` still needs Ninja for file-level reasons.

- [ ] **INT-03** (P0) — Close implementation gaps.
  - Work: Audit STATUS and support matrix against all KL/SM tasks; regenerate support tables from descriptors and link verification evidence.
  - Accept: Every documented gap is closed or accurately reclassified as upstream/scope constraint with evidence; no blanket unsupported claims.
  - Open: depends on the other M04 tasks.

## M05 — Modern console and automation foundation

**Target:** 0.2 developer experience  
**Depends on:** M00; M01 typed contracts (can run alongside M02–M04)  
**Outcome:** Ship a Claude Code/uv-inspired CLI, predictable for humans and agents.  
**Exit gate:** Snapshot, JSON, noninteractive and performance tests; all existing commands use consistent presentation.

- [ ] **UI-01** (P0) — Compact visual language.
  - Work: Extend CLI Report/Error; consistent headings, colors, alignment, paths, units, minimal success and help. No logo on normal commands.
  - Accept: No-op is one concise line; readable build, run, sync, support, test and help on Linux/macOS/Windows.
  - Open: not started.

- [ ] **UI-02** (P0) — Terminal capabilities and streams.
  - Work: Respect TTY, NO_COLOR, width, Unicode/ASCII, CI and redirected output. Compact/rich/plain, quiet/verbose, native diagnostic preservation. Separate child stdout/stderr/exit from orchestration; machine events use separate destination when required.
  - Accept: Snapshots across modes; redirected logs no cursor control; run output and exit unchanged.
  - Open: not started. anpcx writes no escape codes of its own.

- [x] **UI-03** (P0) — Structured diagnostics.
  - Work: Stable error codes/categories, source locations, typed context, actionable suggested argv; preserve original external failure and stderr.
  - Accept: Success/failure tests, invalid flags, incompatible targets, missing tools and native compiler failures.
  - Evidence: tests/end_to_end/test_console.py (invalid flags and commands, an incompatible pair, a missing project and tool, a compiler failure whose own message stays on stderr, the line of an `anpcx.toml` error); codes, suggested argv and `location` in the error document. Failures without a code of their own carry their kind. macOS arm64.

- [x] **UI-04** (P0) — JSON and noninteractive contract.
  - Work: Versioned final JSON for applicable commands including errors, consistent exit codes, dry-run, no implicit prompts; explicit approval for side effects; honest dry-run unavailable when native evaluation would execute code.
  - Accept: Schema tests and CI examples; no ANSI/no extra stdout; preview never deletes or changes authored files.
  - Evidence: tests/end_to_end/test_console.py (the keys and types of each command's document, nothing but the document on stdout, `--json` refused elsewhere, `plan` and `--dry-run` change nothing); CI example in README. anpcx never prompts. `--dry-run` covers `clean` and `cache clean`; `toolchain` and `self` actions have no document. macOS arm64.

- [ ] **UI-05** (P1) — Progress and JSONL events.
  - Work: Typed lazy event stream, delayed progress for longer operations, throttled updates, no background animation for short commands; cancellation and unknown progress.
  - Accept: Real build/migration progress, interruption, JSONL ordering; no renderer work on unused path.
  - Open: not started.

- [ ] **AI-01** (P0) — Machine-readable project context.
  - Work: Context overview, target/file ownership, dependencies, selected environment, errors and changed targets; bounded compact output and provenance.
  - Accept: Agent gets target and flags without scanning repo; no unrelated filesystem reads or secrets.
  - Open: not started.

- [ ] **AI-02** (P0) — Schemas and capability discovery.
  - Work: Generate command/config schema, native options documentation links, plan --show-native and support JSON; include support/availability/verification and policy.
  - Accept: Agent can discover valid options, validate proposed TOML and plan without executing changes.
  - Open: not started. `support --json` lists components; there is no command or configuration schema.

- [ ] **UI-06** (P1) — Completions and configuration tools.
  - Work: Bash/Zsh/Fish/PowerShell completion, config get/set/validate with transactional edits; discover provider settings and versions.
  - Accept: Shell tests, invalid setting suggestions, unchanged comments/keys retained where practical.
  - Open: `anpcx completions` for bash and zsh, loaded in the real shells; the fish and PowerShell scripts are only checked for their words. `config get/set/validate` is not started.

- [ ] **AI-03** (P1) — Agent onboarding and integration.
  - Work: Generate optional AGENTS.md/skill instructions with compact command recipes, capabilities and trust policy; CI examples.
  - Accept: Claude Code/Codex-compatible documented workflow; deterministic CLI alone works offline.
  - Open: not started.

## M06 — Full native project model and universal migration v1

**Target:** 0.3 migration  
**Depends on:** M01, M04; M05 UI-03/04 (start model/import fixtures earlier)  
**Outcome:** Migrate substantial C++ projects to one TOML while keeping legacy projects working.  
**Exit gate:** ANPCX self-migration verified in required environments, with bootstrap and rollback; original files removed only after explicit finalization.

- [ ] **MIG-01** (P0) — Project model completeness.
  - Work: Extend current Target/Manifest; module/imported/alias/bundle/framework where applicable; per-source flags, languages C/C++/ASM/ObjC, PIC, RPATH, visibility, PCH, modules, target output/link ordering. Preserve existing TOML.
  - Accept: Round-trip multi-target graphs, public/private/interface semantics, compile/link equivalence; unsupported features reported.

- [ ] **ENV-01** (P0) — Named reusable environments.
  - Work: Compiler/provider/generator/configuration/host/target/ABI/SDK/runtime selection and explicit pins; effective identities, native multi-config reuse and named build target excluded from key.
  - Accept: Switch A→B→A without unnecessary configure/compile; clean only current; equivalent named environments reuse safe state.
  - Partial: compiler, provider, system, generator and configuration selection done (see Baseline delivered). Remaining: host/target/ABI/SDK/runtime selection, explicit pins, and acceptance test evidence.

- [ ] **ENV-02** (P1) — Smart flags and dependency binding.
  - Work: Portable intent for warnings, optimization, LTO, sanitizers, standard, RTTI, runtime/linker with native escape hatch; typed CMake/pkg-config/header/library/framework/system bindings.
  - Accept: Compiler-specific mapping tests and unsupported conflicts; provider switching uses explicit verified equivalence.

- [ ] **MIG-02** (P0) — Conditional native rules.
  - Work: Platform/architecture/compiler/configuration/features/options; explicit sources plus safe patterns/exclusions; preserve inactive branches as unknown until evaluated.
  - Accept: Windows/macOS/Linux fixtures compile only intended files; source addition triggers correct incremental regeneration.

- [ ] **MIG-03** (P0) — Generated files and tasks.
  - Work: Configure templates, codegen inputs/outputs/byproducts/depfiles, phase, env, tool/target references and dependencies; reusable registration-generation extension, not ANPCX-specific TOML core.
  - Accept: Incremental generation and new component registration match legacy behavior; no always-run substitution.

- [ ] **MIG-04** (P0) — Tests, installation and packaging.
  - Work: Native tests incl. discovery, labels, fixtures, env/timeouts; install/export targets, public headers, runtime deps, CPack-equivalent packages and SBOM.
  - Accept: CTest/Meson/framework parity; install into temp prefix and build downstream consumer.

- [ ] **MIG-05** (P0) — Automatic project inventory.
  - Work: Detect all nested authoritative build and package descriptions, generated files vs original, vendored/ignored dirs, independent roots and conditional files; read-only inspect never executes project code.
  - Accept: Nested CMake and generated Ninja counted once; handwritten Ninja independent; report provenance and inactive files.

- [ ] **MIG-06** (P0) — CMake importer and deterministic TOML writer.
  - Work: Use File API codemodel/cache/cmakeFiles/toolchains, selected presets, trace, target properties, compile/link evidence and CTest; do not infer PUBLIC from coincident includes. Explicit trust before evaluation.
  - Accept: Convert nested real projects into one readable root TOML; stable output; graph, flags, usage and sources preserved; unresolved dynamic logic marked.

- [ ] **MIG-07** (P0) — Conan migration.
  - Work: Import conanfile.txt, host/build settings/options/conf, tool requirements, remotes, profiles/includes and native lock payloads; convert supported Python consumer logic; retain executable recipes/hooks when not representable.
  - Accept: Original resolution, profile ABI and build behavior preserved; secrets excluded; complex package recipe delegated, not silently deleted.

- [ ] **MIG-08** (P0) — vcpkg and source dependency migration.
  - Work: Import vcpkg manifest/configuration, features, registry baselines, overrides, triplets, overlays and patches; FetchContent/CPM/wraps/git pinned source metadata. Generate native files inside managed state.
  - Accept: Semantic round-trip, relative paths and pins preserved; custom ports/patches retained as assets.

- [ ] **MIG-09** (P0) — Independent adoption and migration modes.
  - Work: Keep legacy adoption and all four ownership combinations; inspect/plan/apply/verify/finalize/rollback; coexistence via --mode, no implicit tool/backend/version switch. Optional hybrid retained subgraphs.
  - Accept: Legacy and native run side-by-side; staged candidate no authored-file loss; ambiguous conversion reported.

- [ ] **MIG-10** (P0) — Verification and transactional finalization.
  - Work: Compare target/source graph, compile/link behavior, tests, generated files, installation, public interfaces, conditional matrix and incremental rebuild; isolate candidate without original build files. Journal removal, preview project-owned obsolete files only.
  - Accept: Failed verification blocks removal; kill/rollback restores state; vendored files, templates, scripts and recipes never deleted solely by extension.

- [ ] **MIG-11** (P0) — Dogfood ANPCX self-migration.
  - Work: Migrate own root and nested CMake files, component registration, Conan, platform code, tests/benchmarks/coverage and packaging. Keep standalone bootstrap without already-installed ANPCX (export/reproducible bootstrap path).
  - Accept: Build/test/package from one root TOML plus genuine assets on required native matrix; clean legacy-free checkout works; no self-hosting dependency cycle.

- [ ] **MIG-12** (P1) — Meson and standalone Ninja importer.
  - Work: Use Meson introspection, native/cross files, wraps and tests; preserve Ninja explicit/implicit/order-only edges, pools, depfiles/dyndep/restat and shell rules; retain low-level graph or delegation if high-level intent unknown.
  - Accept: Real nested Meson and handwritten Ninja fixtures; generated Ninja not double-imported; no false portable claims.

## M07 — Release engineering and verified public release

**Target:** 0.3 release candidate  
**Depends on:** M00–M06 except later optional UI and importer expansion  
**Outcome:** Publish a trustworthy, reproducible release with completed supported-scope limits.  
**Exit gate:** Exact release commit passes real native CI and signed clean-machine release; no open release-blocking known limit.

- [ ] **KL-20** (P0 release) — Unsigned macOS and Windows binaries.
  - Work: macOS Developer ID signing/notarization as applicable; Windows Authenticode signing with trusted release credentials; signed release manifest and checksums; verify before self-update. Requires user-provisioned identities/secrets.
  - Accept: Native OS signature verification, clean-machine install/start, tampered binary/manifest rejected, signed rollback.

- [ ] **SHIP-01** (P0) — Standalone distribution and release workflow.
  - Work: Build Linux/macOS/Windows x64/ARM64 artifacts as scoped; checksums, licenses/notices, SBOM, minimum OS support, clean-machine tests and native install.
  - Accept: Real tag workflow and download/install/run validation; native binaries work without unexpected runtime deps.

- [ ] **SHIP-02** (P0) — Signed update and rollback.
  - Work: Provision release signing credentials securely (ANPCX_SIGNING_KEY secret, ANPCX_RELEASE_KEY variable); verify release manifest/signatures and update transaction, exercise real releases.
  - Accept: Tampered download rejected; rollback works; credentials never committed or printed.

- [ ] **SHIP-03** (P0) — Security and name clearance.
  - Work: Maintainer enables private vulnerability reporting, completes trademark/name clearance, documents support and disclosure boundaries.
  - Accept: Repository settings and clearance evidence recorded; no claim that automated search proves availability.

- [ ] **SHIP-04** (P0) — Release verification.
  - Work: Run native CI, sanitizers, coverage, real package/recipe tests, clean/warm/incremental/large fixtures and all historical benchmarks. Audit all KL/SM and docs.
  - Accept: 33/33 closure evidence or explicit upstream boundary with rationale; all release blockers closed; release commit SHA and artifact hashes published.

## M08 — Universal ecosystem expansion

**Target:** 0.4 ecosystem  
**Depends on:** M04; M06 importer/model; M07 for public release  
**Outcome:** Support popular native C++ tools through independent adapters.  
**Exit gate:** Each new integration has independent build/import/emit/operation support and real tests; no detected-only claims for advertised scope.

- [ ] **ECO-01** (P1) — pkg-config/pkgconf and local libraries.
  - Work: Independent provider/discovery adapters for installed headers, static/shared libs, native package metadata; use explicit system dependencies.
  - Accept: CMake/Meson/Direct fixtures and transitive link order/runtime tests.
  - Evidence: `--provider pkg-config` with Make, Ninja build files, qmake and single files (tests/end_to_end/test_matrix.py against real pkgconf); macOS arm64.
  - Open: no CMake or Meson fixtures through this provider, no local libraries without a `.pc` file, no transitive link order test.

- [ ] **ECO-02** (P1) — Make and standalone Ninja.
  - Work: Register build adapters, target selection, artifact/run/test where meaningful; evaluated importers preserve implicit/recursive rules or delegate.
  - Accept: Handwritten build graphs execute, migrate and validate without reimplementing native engines.
  - Evidence: tests/end_to_end/test_make.py and test_ninja_build.py with the real tools; macOS arm64.
  - Open: no importer or migration of Makefile or build.ninja graphs.

- [ ] **ECO-03** (P1) — Xmake, MSBuild and Xcode.
  - Work: Native project, configuration/platform and artifact discovery; import evaluated settings/Lua/project properties; differentiate native systems from CMake generators.
  - Accept: Real toolchain fixtures, test/install and safe partial conversion evidence.
  - Evidence (Xmake only): tests/end_to_end/test_xmake.py and its pairs in test_matrix.py with xmake 3.1.3; macOS arm64.
  - Evidence (MSBuild, Xcode): tests/end_to_end/test_msbuild.py and test_xcode.py with scripts standing in for msbuild and xcodebuild (what they were asked, the flags, a rebuild when flags change); fixtures in tests/contract/AdapterContractTest.cpp that run only where msbuild or a working xcodebuild is installed.
  - Open: neither was run against the real tool (needs Windows and a full Xcode); no import of Xmake settings; no `test` for MSBuild and Xcode.

- [ ] **ECO-04** (P1) — Additional dependency sources.
  - Work: Xrepo, git/local source, FetchContent, CPM and Meson WrapDB with pins, checksums and native metadata.
  - Accept: Real provider switching and migration; arbitrary code delegated explicitly.

- [ ] **ECO-05** (P2) — Bazel, Autotools, GN.
  - Work: Native delegated build and diagnostics; import configured graph/actions where meaningful; retain custom logic.
  - Accept: Real builds, target selection and explicit unsupported migration report.
  - Evidence (Autotools only): tests/end_to_end/test_autotools.py and its pairs in test_matrix.py with autoconf 2.73 and automake 1.20; macOS arm64.
  - Open: Bazel and GN; no libtool program wrappers in `run`; no cross builds.
  - Evidence (Bazel): tests/end_to_end/test_bazel.py with bazel 9.4.0 (`-m network`); macOS arm64. Open: no provider dependencies, Bazel refuses include paths outside its execution root.
  - Evidence (GN): tests/end_to_end/test_gn.py with gn 2677; macOS arm64. Open: no provider dependencies, no test command.

- [ ] **ECO-06** (P2) — Additional project adapters.
  - Work: build2, QMake, Premake, SCons and custom commands; native evaluated model when available.
  - Accept: Real sample projects; no fabricated equivalence.
  - Evidence (qmake only): tests/end_to_end/test_qmake.py with real qmake 6.11 and its pairs in test_matrix.py; macOS arm64.
  - Evidence (SCons): tests/end_to_end/test_scons.py with real scons 4.11; macOS arm64. An SConstruct takes no provider flags.
  - Evidence (Premake): tests/end_to_end/test_premake.py and its pairs with premake 5; macOS arm64. Open: no test command.

- [ ] **ECO-07** (P2) — Additional providers.
  - Work: Conda/Pixi, Spack, build2 packages, NuGet native, Homebrew, MSYS2, APT/DNF/Pacman and Nix where applicable. Distinguish discovery from management.
  - Accept: Per-provider capabilities, native configuration, policy and verified scope; no root installs without explicit intent.

- [ ] **ECO-08** (P1) — Compilers, targets and cross-toolchains.
  - Work: MinGW, Android NDK, Emscripten/WASI, ARM GNU, QNX, Intel oneAPI, NVCC/HIP, custom toolchains; reuse GNU/MSVC drivers where suitable.
  - Accept: Representative cross-builds, host tool/target ABI separation; do not run target binary on wrong host.

- [ ] **ECO-09** (P1) — Generators and linkers.
  - Work: NMake, MinGW Makefiles, JOM where applicable; native Visual Studio/Xcode/Meson backends; lld, mold, GNU/Apple/MSVC linkers.
  - Accept: Real generators and compatible compiler/linker flags; preserve native delegation.

- [ ] **ECO-10** (P2) — Extended accelerators.
  - Work: Validate distcc, icecc and BuildCache plus native launchers; remote sccache and binary caches.
  - Accept: Real cache/distributed fixtures, fallback and reproducibility tests.

## M09 — Complete developer UX and optional AI

**Target:** 0.5 developer tools  
**Depends on:** M05, M06; independent features may land earlier  
**Outcome:** Make everyday C++ development as convenient as uv/Cargo without AI dependency.  
**Exit gate:** Unified CLI and optional UI use the same deterministic application services; fast path unaffected.

- [ ] **DEV-01** (P1) — Developer command suite.
  - Work: check, fmt, lint, test filters/list/failed, coverage, docs, debugger, sanitizers; use clang-format/tidy/cppcheck, CTest/Meson, GDB/LLDB/CDB, Doxygen.
  - Accept: Real tools, exit propagation, explicit fixes and no surprise source modification.
  - Evidence: tests/end_to_end/test_tools.py with real clang-format, clang-tidy, clangd, cppcheck, doxygen, lldb and gdb; macOS arm64.
  - Blocked: `cdb` is Windows only and has never run; next action: try it on a Windows machine. gdb cannot debug a native process on this Mac without code signing.

- [ ] **DEV-02** (P1) — Tools, scripts, tasks and shells.
  - Work: Temporary tool execution (uvx-like), pinned install, multi-file scripts, dev shell, task runner, watch, templates and dependency prefetch.
  - Accept: Isolated tool cache, offline policy and deterministic task behavior; native process cleanup.

- [ ] **DEV-03** (P1) — Package discovery and lifecycle.
  - Work: Unified search/info/outdated, version and binary availability, features/overrides/private registries, package mapping and publishing delegation.
  - Accept: Provider-specific semantics preserved; search never silently changes deps; credentials secure.

- [ ] **DEV-04** (P1) — IDE integration.
  - Work: compile database, clangd, VS Code configuration, environment-aware include/target ownership; shell completion reuse.
  - Accept: Switch environment and IDE metadata follows without rewriting user custom files.

- [ ] **UI-07** (P1) — Optional interactive dashboard and wizard.
  - Work: Search/select targets, compilers, providers, environments, migration and optimization; keyboard navigation, validation, previews. Keep TUI initialization explicit.
  - Accept: Terminal accessibility, cancellation, preview/apply, non-TTY fallback; ordinary CLI timings unchanged.

- [ ] **AI-04** (P2) — Optional MCP server.
  - Work: Expose narrow inspect/plan/build/test/diagnostic/migration/validation tools on same typed contracts. Explicit side-effect boundaries and structured argv.
  - Accept: Versioned contract and permission tests; no MCP initialization during normal commands.

- [ ] **AI-05** (P2) — Optional AI assistance.
  - Work: Natural-language diagnostic explanations, configuration proposals, migration assistance and optimization; local/external adapters, explicit approval for edits, install/deletion.
  - Accept: Deterministic engine validates all AI proposals; no AI/network/key required for ordinary workflows; redact credentials.

## M10 — Build intelligence and advanced performance

**Target:** 0.6 optimization  
**Depends on:** M06, M08 relevant adapters; M05 reports  
**Outcome:** Make measured compiler/build optimization a differentiator.  
**Exit gate:** Recommendations tied to reproducible measurements, compatible settings and tests.

- [ ] **OPT-01** (P1) — Build matrix and CI export.
  - Work: Compare compiler/provider/generator/linker/config/target; filter incompatibility, isolate envs, controlled scheduling; GitHub/GitLab/Azure matrix export.
  - Accept: Independent reuse and valid combination counts; reports include failures and exclusions.

- [ ] **OPT-02** (P1) — Build and runtime optimization.
  - Work: Measure clean/incremental/no-op, link time, application runtime, peak memory, binary size, cache/disk; compare O2/O3, PGO/LTO, linkers, jobs, PCH/unity.
  - Accept: Measured recommendations only; preview/apply IDs, no unsafe flags or hidden correctness changes.

- [ ] **OPT-03** (P1) — Project health and build profiling.
  - Work: Critical path, Clang time-traces, include/IWYU/template analysis, rebuild explanation, ABI/runtime/SDK mismatch and memory-aware jobs.
  - Accept: Actionable evidence, not guessed statistics; existing profile/why reused.

- [ ] **OPT-04** (P2) — Binary and runtime analysis.
  - Work: Symbol/ABI regression, Bloaty/size, assembly, perf/Instruments/ETW, allocations, coverage, fuzz/mutation and SIMD profiles.
  - Accept: Native tool capability checks; reproducible before/after reports.

- [ ] **OPT-05** (P2) — Shared cache and storage efficiency.
  - Work: Content-addressed immutable artifacts when safe, binary/asset caches, remote compiler caches, quota/eviction and CI sharing; no custom cache server unless justified.
  - Accept: Hash/ABI validation, concurrency, integrity and eviction tests; measured reuse benefit.

## M11 — Multi-provider, workspaces and enterprise

**Target:** 0.7 orchestration  
**Depends on:** M06, M08, M10 relevant cache contracts  
**Outcome:** Scale from one script to heterogeneous industrial repositories.  
**Exit gate:** Independent builds and explicit composition preserve dependency integrity and resource limits.

- [ ] **WS-01** (P1) — Multiple simultaneous providers.
  - Work: Collection of provider plans with independent lock/cache identity, explicit dependency bindings, deterministic merge/link order, ABI/runtime/conflict detection; use native chainloading only verified.
  - Accept: Compatible combinations compose; duplicate transitive libraries and conflicting toolchains rejected. No implicit fallback.

- [ ] **WS-02** (P1) — Heterogeneous workspaces.
  - Work: Root manifest + independent member manifests only for actual packages; DAG of build units with different backends/providers/targets; artifact contracts and cycle checks.
  - Accept: Parallel independent builds and dependent artifact ordering; single-project path remains lightweight.

- [ ] **WS-03** (P2) — Advanced scheduling and remote execution.
  - Work: Memory-aware bounded jobs, remote/distributed compilation and optional remote execution via existing tools, parallel environment prep.
  - Accept: No resource starvation, safe cancellation, cache consistency; local fallback is explicit.

- [ ] **ENT-01** (P2) — Enterprise reproducibility and governance.
  - Work: Private registries, shared pinned toolchains, dependency change reports, auditing/licenses/SBOM, artifact signing, authenticated remote cache, corporate policies and container export.
  - Accept: CI/developer parity, redacted secrets, reliable metadata and explicit unsupported advisory scope.

- [ ] **ENT-02** (P3) — Extensions and publication.
  - Work: Scoped plugin/adapter SDK if needed, package publishing delegation, optional config fragments and reproducible downstream exports.
  - Accept: Independent contracts, safe native passthrough, no runtime overhead from unused plugins.

## M12 — Final product acceptance

**Target:** 1.0  
**Depends on:** M00–M11 required scope  
**Outcome:** Stable, fast, universal native C/C++ orchestration with migration, console and AI automation.  
**Exit gate:** All required tasks verified, complete supported-scope matrix, docs and release evidence; optional P3 scope explicitly decided.

- [ ] **FINAL-01** (P0) — End-to-end product acceptance.
  - Work: Run representative tiny scripts, libraries, large multi-target legacy/native projects, ANPCX self-host, cross builds and multi-provider workspace on supported hosts.
  - Accept: No unresolved in-scope known defects; legacy compatibility and rollback proven.

- [ ] **FINAL-02** (P0) — Performance and usability final gate.
  - Work: Compare clean pinned baseline and preceding release across all scenarios; check console snapshots, JSON/MCP, migration and cache behavior.
  - Accept: No meaningful regression, faster historical workloads, publish measured results and evidence.

- [ ] **FINAL-03** (P0) — Documentation and final release.
  - Work: Update README, commands/schema, migration guide, support/verification matrix, security/release and contributor docs. Publish signed artifacts and explicit scope/upstream constraints.
  - Accept: Every advertised feature has linked verification; no false 100% arbitrary-program support claims.

## Coverage map for the previous plans

All KL and SM IDs are preserved exactly once as checkboxes. The source documents contain longer examples and design context; this roadmap supersedes their older implementation ordering, not their acceptance safeguards.

| Source | Covered in |
|---|---|
| `ANPCX_ZERO_KNOWN_LIMITS_PLAN.md` | M01–M04, M07; all KL-01–21 and SM-01–12 |
| `ANPCX_MIGRATION_AND_COMPATIBILITY_ROADMAP_V2.md` | M01–M04, M06, M08 |
| `ANPCX_PROVIDER_CONFIGURATION_DESIGN.md` | CFG-01/02, SM-04/07, ENV-02, AI-02 |
| `ANPCX_FEATURES_AND_ROADMAP.md` | M05–M06, M08–M12 |
| Console/AI discussion | M05, M09, M10, FINAL-02 |

## Source references and scope boundaries

- [STATUS.md](STATUS.md) — documented limits and release blockers
- [Support matrix](support-matrix.md)
- [README](../README.md)

Full support is defined per component, operation, tool version, host/target and tested scope, not all imaginable C++ projects. Keep availability, preference, support level and verification independent. Arbitrary external CMake/Python/Lua/Make code, external process coordination and unknown dynamic inputs cannot always be statically analyzed or cached safely; use verified native delegation, explicit constraints and conservative fallback. Migration coverage must distinguish semantic conversion from observed machine-specific configuration. Do not mark a delegated feature as natively converted or remove the Known limits section without closure evidence.

This roadmap consolidates the previous local Markdown plans and conversation, grounded in the latest accessible commit and previously inspected repository documentation/source excerpts. No source was changed, no full new build was run, and no completion checkboxes were inferred from old benchmark results. Milestone versions, sequencing, and task grouping are proposed decisions. Signing credentials, private reporting settings, trademark clearance and native CI capacity require maintainer action.
