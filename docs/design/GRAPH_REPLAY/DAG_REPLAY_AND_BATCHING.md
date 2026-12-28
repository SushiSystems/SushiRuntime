# DAG replay, device-sized capture, and batched chains

Phases 9 to 13 of [GRAPH_REPLAY](README.md). This page holds why device graphs lost to the CPU at
higher node counts and the runtime architecture that answers it.

## The four causes

Reading the execution, task and API modules beside SushiBLAS and SushiEngine before phase 9 gave
four structural bottlenecks on the runtime side. Phase 9 removed the second. Phase 12 and the built
part of phase 10 removed the first, except for a window with a device slot. The third and the fourth
stand.

### 1. Layer 2 was unreachable from real consumer graphs

`ChainReplay` (`modules/engine/execution/source/chain_replay.cpp`) passed its unit tests, yet no
simulation graph of SushiEngine entered it:

- **Task-body refusal.** `ChainReplay` refused every `ExecutionMode::Host` node, and every
  fixed-count `Compute::for_each` in SushiEngine was one: it lowered through
  `SushiBLAS::IndexOps::for_each` to `Recorder::task(...)`. On a static `Graph` any two independent
  ones also demoted the whole graph to `TaskScheduler`, since `classify_chain()` refuses unordered
  host work there (`UnorderedHostWork::Refused`), and each node then paid the driver's locks
  ([SUBMIT_FUNNEL.md](SUBMIT_FUNNEL.md)) and a `host_dependencies` vector. Such a launch is now a
  `SubmitForm::Fixed` command group, which chains and records. A body of several kernels records
  once its caller promises fixed work ([phase 23](README.md#what-a-recording-refuses)).
- **Late-window refusal.** Every late-count `for_each` (every ECS chunk system and dynamic
  `CONTINUUM` tile or particle kernel) lowers through `sized_from_device(...)`, which sets
  `bindings->device_count`. `ChainReplay` refuses every `LateWindow` with a device count or base
  slot, although `late_window.hpp` launches those kernels at a fixed `capacity` and reads the slot on
  the device. This refusal stands.
- **Device-sized primitives and resolvers.** Late-count reductions, prefix scans, segmented
  reductions and counting sorts emit `SubmitForm::DeviceSized` plus a count-resolver node. Both were
  refused; both record now, the resolver as `Fixed` when no host provider feeds it.

### 2. Single-lane serialization destroyed GPU concurrency

Before phase 9 `ChainReplay` recorded from an `in_order` queue, which gives a linear single-lane
`command_graph`: an implicit full-grid barrier between every pair of consecutive nodes. `ChainRun`
still submits its nodes one after another onto one `in_order` queue.

`SUBMIT_FUNNEL.md` already measured the penalty on the target RTX 3080 Ti (51-node DAG, ~24 us per
kernel, profiling off):

| Shape | Lanes | Wall time (us) |
| --- | --- | --- |
| Recorded `command_graph`, 1 lane (the shape before phase 9) | 1 | 1006 |
| Recorded `command_graph`, 4 lanes | 4 | 267 |
| Recorded `command_graph`, 12 lanes | 12 | 195 |
| Funnelled single in-order queue | 12 | 1059 |
| Funnelled out-of-order queue | 12 | 607 |

A single-lane recorded graph saves host submission time but throws away 5.16x of device
concurrency. As node count grows (independent ECS chunks, independent body reductions, disjoint
constraint bands), serial execution on the GPU scales linearly with node count while a multi-core
CPU runs independent nodes across cores.

### 3. Host-USM replay words stall warps over PCIe and serialize multi-step runs

Under phase 6, `ChainReplay` stores late-window control values in host-USM words
(`LateBindings::replay_words`) and waits for the step before it whenever the recording reads host
words. That causes two penalties:

1. Every work-item of every `LateWindow` kernel dereferences host-USM pointers across PCIe instead
   of reading device L2/VRAM.
2. Multi-step `run(steps)` drains the entire GPU on the host between every step, eliminating
   back-to-back device pipelining.

### 4. `RunBatch` bypasses Layer 1 and Layer 2

`RunBatch::run_async()` (`submit_batch()` and `finish_batch()` in
`modules/surface/api/source/step_run.cpp`) calls `engine.submit_sequence(sequence)` and stamps
`report.layer = ExecutionLayer::Scheduler` (`finish_batch()`). A multi-graph tick (`Head`, `Lean` repeated `S - 1` times, `Last`, `Tail`)
therefore faces a bad choice: issue four separate blocking `Graph::run()` waits on Layer 1, or
pack them into `RunBatch` and lose Layer 1 and Layer 2 altogether.

## Architecture

### Explicit-DAG `command_graph` construction (phase 9)

`ChainReplay` records through `sycl_ext_oneapi_graph`'s explicit graph building API
(`command_graph<graph_state::modifiable>`):

- Record one graph node per `CompiledGraph` node, in topological order, and name the nodes it
  follows. `make_edge` afterwards would check for a cycle at every edge.
- Name them by event: a private out-of-order queue in recording state is handed each node's command
  group, or its task body, with the events its sources returned. A task body makes several nodes, and
  `command_graph::add` takes one command group.
- Finalize once into `command_graph<graph_state::executable>` and submit it on the device's untimed
  queue.

Determinism is unchanged. Every data hazard is already encoded in the compiled DAG's edges from
declared byte-interval accesses; independent nodes touch disjoint intervals (or read-only shared
intervals), and every reduction or scan fixes its fold tree independently of execution timing.
Inside the finalized `CUgraphExec`, independent nodes execute concurrently across SMs in one host
submission without per-node driver calls or `TaskScheduler` worker contention.

Fallback stays intact: if the backend rejects explicit `command_graph` construction or
finalization (for example, an OpenCL CPU runtime with limited graph support), `ChainReplay` logs
once and falls back to queue recording or Layer 1 for that plan's lifetime.

### Replayable device-sized, late-window, and resolver nodes (phase 10)

Every capacity-launched node whose work-items read live bounds from memory has a fixed ND-range at
record time and belongs in Layer 2:

1. **Late-count resolvers (`emit_late_count_resolver.hpp`).** A resolver kernel that computes
   derived counts purely on the device from device-accessible slots carries `SubmitForm::Fixed`,
   not `SubmitForm::StepBound`. Only a resolver that reads mutable host-only pointers outside the
   parameter slab stays `StepBound`.
2. **`DeviceSized` nodes (`emit_device_sized.hpp`).** Recorded: the recording holds the
   capacity-sized kernel that reads `*live_count` from device memory, as its Layer 1 launch does.
3. **`LateWindow` nodes with `device_count` or `device_base` (`late_window.hpp`).** Lift the
   refusal in `node_refusal()` (`chain_replay.cpp`). These nodes already launch at fixed `capacity`
   and read their count and base slots inside the kernel.
4. **Refusal boundary stays narrow.** Only native host nodes, task bodies without phase 23's
   promise, host-swapped `State` rules, and untested backends remain refused from Layer 2.

### Device-resident parameter slab for replay words (phase 11)

Replace scattered host-USM `replay_words` allocations with a single contiguous parameter slab per
recorded plan:

- **Layout:** At record time, `RecordedChain` assigns each `LateWindow` (and any host-provided
  count slot) a 32-byte aligned offset inside one device-resident `USMKind::Device` buffer, backed
  by a matching pinned host staging buffer (`USMKind::Host`) of the same size.
- **Ring depth `D` (default 2 or step-windowed):** Allocate `D` contiguous slots in both the host
  staging slab and the device parameter slab (`slot = step_index % D`).
- **Coalesced upload node:** Add one `h.memcpy(device_slab + slot_off, host_slab + slot_off,
  slab_bytes)` root node at the front of the `command_graph` (or submit one async `memcpy` before
  `ext_oneapi_graph` when stepping across ring slots with an offset or graph-node parameter).
  Every `LateWindow` kernel reads its enabled flag, count, and base from the device slab in VRAM/L2
  rather than over PCIe.
- **Eliminating the inter-step host stall:** For `run(steps)` where host-provided words are
  constant across substeps or pre-populated per step into distinct ring slots, `ChainReplay` stops
  calling `last_->wait_and_throw()` between steps. A host wait happens only when a caller's
  `before_step` callback mutates the single active slot while `D == 1` or when all `D` slots are
  in flight.

### Direct replayable kernel contract for BLAS and consumer adapters (phase 12)

`Recorder::task` (`ExecutionMode::Host`) exists for host bodies that perform arbitrary queue work
not representable as a single command group. Using it as the default lowering for fixed-count
single-kernel launches (`SushiBLAS::IndexOps::for_each` via `GraphTaskSink::add_pair`) hides a
pure device kernel behind an opaque `ExecutionMode::Host` wrapper.

- Expose a direct command-group / fixed-kernel recording entry point on the recorder seam (or
  route fixed-count kernels through existing `Recorder::kernel` / `add` with `SubmitForm::Fixed`
  and explicit declared `Reads`/`Writes` regions) that `SushiBLAS::GraphTaskSink` calls when a
  functor lowers to one device kernel (or a known sequence of fixed command groups).
- Keep `Recorder::task` strictly for multi-submission or host-orchestrated bodies.
- Outcome: fixed-count `for_each` nodes stop triggering `UnorderedHostWork::Refused` on static
  graphs (staying on Layer 1/2 instead of falling back to `TaskScheduler`), stop allocating
  `host_dependencies` vectors on every dispatch, and become directly capturable in Layer 2's
  explicit `command_graph`.

### Chained and replayed `RunBatch` (phase 13)

Extend `RunBatch` (`modules/surface/api/source/step_run.cpp`) so multi-graph sequences execute on
the highest layer all constituent plans support instead of hardcoding `ExecutionLayer::Scheduler`:

- **Classification:** Before submission, inspect every `BatchStep` plan. If all plans are
  chainable on one device, profiling is off, and no step requires host-between-steps reads, run the
  batch through a single device-timeline sequence driver:
  - Each `BatchStep` whose graph opted into `allow_replay(true)` and recorded cleanly submits via
    `queue.ext_oneapi_graph(exec)` (`ExecutionLayer::Replay`), repeated `entry.steps` times.
  - Each remaining chainable `BatchStep` submits via `ChainRun` (`ExecutionLayer::Chain`) onto the
    same device queue.
  - All steps in the batch share **one** device timeline and **one** completion event or external
    semaphore signal (`BB_1_VULKAN_INTEROP.md` phase 2b), with **zero** host waits between graphs
    or substeps.
- **Fallback:** If any plan in the batch is non-chainable (multi-device, native host node, or
  host-read hazard), keep the existing `SchedulerExecutionEngine::submit_sequence` path unchanged.
- **Report accuracy:** `RunReport::layer` reports `Replay` when every step replayed, `Chain` when
  all steps ran on Chain/Replay, and `Scheduler` on fallback.

## SOLID seams and boundaries

- **Explicit graph construction** stays inside `ChainReplay` (`modules/engine/execution`),
  behind the same `RecordedChain` abstraction; `ChainRun`, `CompiledGraph` callers, and the public
  `Graph` API do not change.
- **Parameter slab management** belongs to `ChainReplay` and `LateBindings`; step providers keep
  writing plain values without knowing whether the words land in host memory or a device slab.
- **`RunBatch` layer dispatch** reuses `ChainRun` and `ChainReplay` step submitters through one
  internal sequence interface rather than duplicating submission loops inside `step_run.cpp`.
- **Cross-repo contract:** Phase 12 requires a matching update in `SushiBLAS`
  (`LAYERED_EXECUTION` phase 28: `GraphTaskSink::add_pair` / `TaskRecorder::record_pair`) so
  fixed-count `IndexOps::for_each` targets `Recorder`'s `SubmitForm::Fixed` command-group path
  rather than `Recorder::task`. Phase 11 pairs with SushiEngine lifting `require_host_count` so
  `Residency::Device` count buffers flow directly into device-resident parameter slabs.

## Verification and measurement plan

Nothing in phases 9 to 13 is assumed to beat the CPU until measured on the target CUDA GPU (RTX
3080 Ti) and OpenCL CPU backends:

1. **Bitwise equivalence:** Every phase adds tests asserting bit-identical outputs between
   `Scheduler`, `Chain`, and explicit-DAG `Replay` on wide multi-lane DAGs, device-sized scans/sorts/
   reductions, `LateWindow` sweeps with changing per-step counts, and multi-graph `RunBatch` runs.
2. **Runtime microbenchmarks (`sr bench` / `benchmark_graph` / `benchmark_dynamic_graph`):**
   Measure wall time per step across 16, 64, 256, and 1024 nodes (both 1-lane chain and wide
   multi-lane DAGs) comparing `HostStepRun`, `Scheduler`, `ChainRun`, 1-lane `ChainReplay`, and
   explicit-DAG `ChainReplay`.
3. **Hardware verification (Nsight Systems / Nsight Compute):** Confirm a multi-graph `CONTINUUM`
   and `ECS` tick issues one batched graph sequence with concurrent kernel overlap inside
   `CUgraphExec`, zero inter-substep `cuStreamSynchronize` stalls, and zero PCIe reads from
   host-USM count words.

## Owner decisions (decided 2026-12-17)

1. **Phase 12 recorder seam:** Reuse `Recorder`'s existing `SubmitForm::Fixed` command-group path
   (paired with `SushiBLAS` `LAYERED_EXECUTION` phase 28) rather than introducing a duplicate
   public verb. The path bound no operand and named no device, so on 2026-12-22 its verb
   `raw_kernel` gained the handle form `task` has, and `dispatch_device()` names the device the
   command group is built for.
2. **Phase 13 `RunBatch` mixed-layer reporting:** When a batch mixes `Replay` and `Chain` plans,
   report `ExecutionLayer::Chain` alongside per-layer step counts in `RunReport` so `Replay` is
   never over-reported.
