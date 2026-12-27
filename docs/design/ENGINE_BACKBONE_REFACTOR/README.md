# SushiRuntime: engine backbone refactor

**Status:** Open — phases 1-9 to be verified
**About:** The runtime's simulation core is already the right machine: dependency-inferred DAG, compile-once replay, late-bound sizes and bases, fixed-order deterministic reductions, interval-exact...
**Modules:** none

The reductions, the prefix scan and the counting sort this page names are SushiBLAS's;
[the design map](../README.md#names-that-left-the-runtime) says how to read them.

## Problem

When this plan was written the runtime's simulation core was the right machine: a
dependency-inferred DAG, compile-once replay, late-bound sizes and bases, fixed-order deterministic
reductions, interval-exact region boundaries and an async step. The gaps were at the **edges**: the
branch was unmerged and unadopted (phase 1), simulation results could not reach Vulkan without a
host round-trip (phase 2), the runtime behaved as the machine's sole tenant (phase 3), the build
flags undermined the determinism the API promises (phase 4), no out-of-tree consumer could link it
(phase 5), and no player machine could run it (phase 6). Those six, in that order, are the backbone
refactor. Phases 7, 8 and 9 are the maturation tail. The phase table says which of them stand.

Where the runtime was absent, the engine routed around it and recorded why: audio's real-time mix
sidesteps the runtime, the atmosphere tier chose Vulkan compute and wrote the reason down, and
cosmetic particles and skinning shipped as Vulkan compute with the runtime's SYCL kernel surviving
only as a correctness oracle. Every one of these is a boundary lesson the plan takes as input, not
as damage to undo.

## Solution

**Mandate.** SushiEngine is the head; SushiRuntime is the backbone. This document plans the
runtime refactor that makes that relationship the fastest, strongest, most operable one available:
shaped by what the engine *actually does and actually needs*, not by what a general compute
runtime might want to become. It extends, and does not replace,
[`SIMULATION_ENGINE_SUBSTRATE_PLAN/`](../SIMULATION_ENGINE_SUBSTRATE_PLAN/README.md) (its phases 1 to 8) and
`PHYSICS_SUBSTRATE_IMPLEMENTATION.md` (LAYERED_EXECUTION phases 16 to 22). Its work
packages are this topic's phases 1 to 9.

### Principles

**P1: Usage shapes the API; v0.x is the time to break.** The owner's decision: no
`supports()`-style capability hedging, no compatibility shims before v1.0.0. The API is shaped
once, from the real consumer's call sites, and then frozen. Every package below states its API
changes plainly as changes.

**P2: The boundary rule, kept.** The engine's governing rule (its `ARCHITECTURE.md` §1): *"A
feature that only composes the runtime's public API belongs in the engine. A feature that needs
the runtime to do something it cannot yet do belongs in SushiRuntime."* Corollaries already
locked: graph colouring stays engine-side (L8); DSP math stays engine/SushiBLAS-side; the runtime
owns ordering, memory, scheduling, and determinism of the *mechanism*.

**P3: Determinism is the product.** Same-binary, same-device determinism is the one property
that makes this runtime a better backbone for SushiLoop than raw Vulkan compute. Anything that
weakens it silently (build flags, default-on rebalancing, schedule-dependent arithmetic) is a
defect even when it is faster.

**P4: The sim domain, not render resources.** The atmosphere rejection is scope guidance:
*"[the runtime's] value is in the deterministic simulation domain, where the data does not have
to become something the rasteriser samples."* Phase 2 exists to let simulation *output* flow to the
renderer; it is not an invitation to move render-resource computation into SYCL.

**P5: A claim is only real if a TU instantiates it.** The `add_reduce` incident: the engine
called an API that did not exist, and `-fsyntax-only` blessed it for weeks because nothing
instantiated the template. Both repos adopt the build rule: every public runtime API the engine
leans on has at least one engine-side TU that instantiates it, and every runtime feature ships
with a consumer-shaped example compiled in CI.

**P6: Co-tenant, not sole tenant.** Inside a game the runtime shares the machine with a render
thread, an audio callback, asset I/O and the OS compositor. Before phase 3 it assumed it owned the
machine: workers pinned to cores 0…N−1, `hardware_concurrency()` threads and a background
rebalancer on by default. Every scheduling default is chosen for a shared machine.

### What this plan deliberately does not do

Recorded so it is not re-proposed: the same discipline the atmosphere doc uses.

- **No render-resource workloads.** Cloud noise, LUT bakes, PSO-adjacent work stay in Vulkan
  compute. Phase 2 moves simulation *output* toward the renderer, never the reverse (P4).
- **No cross-architecture determinism.** L3 ruled it out; the engine's conformance tolerance
  (`1e-9`, FMA codegen differences) is the accepted boundary. Phase 4 hardens *same-binary,
  same-device* determinism only.
- **No DSP math, no BLAS.** FFT/convolution/filters belong to the engine and the future
  SushiBLAS; the runtime provides the data plane and the batch offload path. The audio descope
  stands.
- **No capability-flag hedging.** Per the owner's direction: the API is shaped to the sim
  profile and broken freely until the freeze; `supports()`-style surface is explicitly rejected.
- **No engine-side colouring or islanding in the runtime.** L8's split is working: the tracker
  orders, the domain colours. LAYERED_EXECUTION phases 18 and 21 gave the mechanism; the policy stays above.
- **No distributed-layer work in the game path.** The master/worker layer stays optional,
  zero-cost when off, and untouched by this program except where phase 5's define hygiene brushes
  it.

## Literature review

None.

## Design

The plan is nine work packages. Each page below holds one package; this page holds what they
share.

### The packages

| Phase | Title | Size | What it unblocks |
|---|---|---|---|
| Phase 1 | Merge & adopt LAYERED_EXECUTION phases 16 to 22 | S (runtime) + M (engine) | P8 collision-in-graph, islands, engine deletes its reduction; ends the two-truths state |
| Phase 2 | Vulkan interop: external memory import + sync export | L | Zero-copy `CONTINUUM` skins/fields, VFX sim, render extract, skinning palettes |
| Phase 3 | Co-tenancy: thread & scheduling policy | M | Editor/game co-existence, audio thread safety, jitter floor |
| Phase 4 | Determinism contract: flags, fp64, conformance | S–M | SushiLoop rollback guarantee; kills the silent `-march=native`/`/fp:fast` hazard |
| Phase 5 | Consumer linkage & packaging | M | `find_package(SushiRuntime)`, out-of-tree engine builds, versioned pinning |
| Phase 6 | Ship path: multi-vendor, AOT, cache, zero-device | L | A game binary a player can run |
| Phase 7 | Data-plane maturation | M, incremental | Batched transfer, buffer growth, report-free runs, pool decision, device sort |
| Phase 8 | Async depth: pipelined steps, deadlines | M–L | Sim/render overlap, audio batch-DSP on the fluent API |
| Phase 9 | Platform posture: decide, document, spike | S (decide) | The cross-platform plan stops guessing |

### Sequencing

```
1   merge & adopt          ──►  everything (it is the current-truth reset)
3   co-tenancy      ┐
4   determinism     ├── parallel, small, no cross-deps; land before or beside 2
5   linkage         ┘
2a  interop import         ──►  2b sync export ──► engine zero-copy milestones
6a  fat binary  ──► 6c AOT/cache ──► 6d redist   (6b any time; 6e with 6a)
7   continuous behind 1 (item 5 sort after adoption; item 4 decision before freeze)
8   after 2 + 3 (overlap needs both halves)
9   decision + docs now; spikes whenever a desktop lull allows
v1.0.0 freeze: after 5 + 4 land and phase 7 items 4/6 are decided — the freeze list in
docs/backlog/README.md gains exactly those entries.
```

The dependency worth stating twice: **v1.0.0 must not be tagged before phases 4 and 5.** A frozen
API whose build flags still leak `-march=native` to consumers, or that still cannot be consumed
out of tree, freezes the two things most worth fixing.

### Proof obligations

Every package lands with the test that would fail without it, per house rule.

| Phase | Test | Fails without the change |
|---|---|---|
| Phase 1 | engine conformance vs tagged v0.2.0; substep counts bit-identical across reduction swap | engine still solving on hand-built reduce, or drift between the two reducers |
| Phase 2a | `interop_demo`: kernel writes imported Vulkan buffer, contents verified, zero copies | no import entry point exists |
| Phase 2b | Vulkan stub waits on exported semaphore, reads without host sync | only host-side `wait()` orders the two APIs |
| Phase 3 | reserved-core test: no runtime thread on cores the config excludes; zero allocs in steady-state tick with `run(RunReport&)` | worker 0 pins to core 0; report allocates every run |
| Phase 4 | graph-level byte-equality at worker counts {1,2,max}; red if `/fp:fast` restored | reassociation changes host folds between builds |
| Phase 4 | `require_fp64` filters devices; empty-list error is precise | fp64-less device fails mid-kernel with a driver error |
| Phase 5 | out-of-tree `find_package` consumer builds and runs on CPU lane; inherited-flags assertion | no Config package; consumer inherits `-Werror`/`-march` |
| Phase 6a | one `cuda;cpu` binary passes suite on NVIDIA lane and POCL lane unmodified | one vendor per binary |
| Phase 6b | `try_create` returns error (not throw) with device filter emptied | `Runtime::create()` throws; game cannot boot |
| Phase 6c | cold-start ≤ stated budget with warm persistent cache | first-run JIT stall unbounded and unmeasured |
| Phase 6d | redist component matches manifest exactly | shipped binary missing `ur_loader`/adapter/hwloc |
| Phase 7 item 1 | N-range write is one submit (asserted via profiling counters) | N synchronous memcpys |
| Phase 7 item 2 | `rebind` + next `run()` rebuilds; stale-pointer path impossible by construction | animation-style manual realloc + silent capture hazard |
| Phase 8 item 1 | `wait_for` returns at deadline with step still running; later `wait` completes it | only blocking `wait()` exists |

The engine-side execution and simulation contracts live in SushiEngine's
`docs/design/EXECUTION/README.md` and `docs/design/CONTINUUM/README.md` (the owner ended work on the
legacy matter, water, atmosphere, and rigid-body solvers on 2026-12-17). The runtime-side
histories are [`PHYSICS_SUBSTRATE_REQUIREMENTS.md`](../LAYERED_EXECUTION/PHYSICS_SUBSTRATE_REQUIREMENTS.md)
and the physics substrate implementation document in the version history. The long-horizon substrate program is
[`SIMULATION_ENGINE_SUBSTRATE_PLAN.md`](../SIMULATION_ENGINE_SUBSTRATE_PLAN/README.md), whose phase 5
(reductions, delivered) and phase 6 (multi-device, long horizon) this plan slots around, and whose
phase 8 (native CPU path) is referenced by phase 6b.

## Phases

| Id | Phase | State |
| --- | --- | --- |
| 1 | [Merge and adopt](BB_0_MERGE_AND_ADOPT.md): the runtime side is done; the engine side adopts the seams | building |
| 2 | [Vulkan interop](BB_1_VULKAN_INTEROP.md): external memory import (2a) is built; completion export (2b) is not | building |
| 3 | [Co-tenancy](BB_2_CO_TENANCY.md): thread and scheduling policy | built |
| 4 | [Determinism contract](BB_3_DETERMINISM_CONTRACT.md): flags, fp64, conformance | built |
| 5 | [Consumer linkage and packaging](BB_4_CONSUMER_LINKAGE.md) | built |
| 6 | [The ship path](BB_5_SHIP_PATH.md): multi-vendor, AOT, cache, zero-device. Built: a list of vendors and architectures per build, a creation that returns an error without a device, the redistributable files and `sr package`, CUDA on Windows. Missing: the kernel cache directory and the cold-start benchmark (6c) | building |
| 7 | [Data-plane maturation](BB_6_DATA_PLANE.md): the pool decision, the reused report and SushiBLAS's fixed-order device sort are done. Missing: batched ranges and transfer nodes (item 1), a rebound buffer (item 2) and the place of `State` in the API (item 6) | building |
| 8 | [Async depth](BB_7_ASYNC_DEPTH.md): pipelined steps, deadlines | planned |
| 9 | [Platform posture](BB_8_PLATFORM_POSTURE.md): decide, document, spike | planned |

### Work

<!-- work:begin -->
No open work.
<!-- work:end -->

## Open questions

- Phase 2b is locked to `VK_SEMAPHORE_TYPE_TIMELINE` wait/signal attachment (`ExternalSemaphoreOp`)
  on Chain, Replay, and `RunBatch` (decided 2026-12-17), paired with `BB_6` `add_download` for
  1-tick pipelined async D2H diagnostic readback.
- Phase 1's adoption by the engine's legacy physics is closed (owner ruling 2026-12-17); new engine
  adoption targets `CONTINUUM` and `ECS`.
