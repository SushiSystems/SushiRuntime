# DAG replay, device-sized capture, and batched chains

Phases 9 to 13 of [GRAPH_REPLAY](README.md). This page maps why device graphs still lose to the
CPU at higher node counts and sets the runtime architecture that fixes it.

## Root causes verified in the tree

Reading the execution, task, and API modules beside SushiBLAS and SushiEngine isolates four
structural bottlenecks on the runtime side.

### 1. Layer 2 is unreachable from real consumer graphs

`ChainReplay` (`modules/engine/execution/source/chain_replay.cpp`) exists and passes its unit
tests, yet real simulation graphs from SushiEngine never enter it:

- **Task-body refusal (`chain_replay.cpp:255`).** Every fixed-count `Compute::for_each` in
  SushiEngine lowers through `SushiBLAS::IndexOps::for_each` and `GraphTaskSink::add_pair` to
  `Recorder::task(...)` (`ExecutionMode::Host`, `submits_device_work_ = true`,
  `SubmitForm::StepBound`). `ChainReplay` refuses every `ExecutionMode::Host` node. Worse, on a
  static `Graph`, `classify_chain()` (`chain_plan.cpp:284-294, 360-364`) defaults to
  `UnorderedHostWork::Refused`: any two independent fixed-count `for_each` nodes demote the entire
  graph off `ChainRun` onto `TaskScheduler`, where `SubmitFunnel` is off by default and every node
  pays multi-threaded driver lock contention (65 to 208 us per submit in
  [SUBMIT_FUNNEL.md](SUBMIT_FUNNEL.md)) plus a `host_dependencies` vector allocation
  (`task_submission.cpp:58, 115`).
- **Late-window device-count refusal (`chain_replay.cpp:261-265`).** Every late-count `for_each`
  (every ECS chunk system and most matter kernels) lowers through `sized_from_device(...)`, which
  sets `bindings->device_count`. `ChainReplay` refuses every `LateWindow` with a device count or
  base slot, even though `late_window.hpp:231-250` already launches those kernels at fixed
  `capacity` and reads `*count_slot` on the device.
- **Device-sized primitive and resolver refusals (`chain_replay.cpp:266-271`).** Late-count
  reductions, prefix scans, segmented reductions, and counting sorts emit `SubmitForm::DeviceSized`
  plus a count-resolver node from `emit_late_count_resolver.hpp:65`, which leaves
  `SubmitForm::StepBound`. `ChainReplay` refuses both, even though `emit_device_sized.hpp:105`
  already launches at fixed `capacity` and bounds-checks `*live_count` on the device. Grid sort and
  reductions are roughly 79% of a matter substep's dispatches (`README.md`).

### 2. Single-lane serialization destroys GPU concurrency

Both `ChainRun` (`chain_run.cpp:62`) and `ChainReplay` (`chain_replay.cpp:185-201`) submit nodes
sequentially onto one `in_order` queue. Recording from an `in_order` queue produces a linear
single-lane `command_graph`, inserting an implicit full-grid barrier between every pair of
consecutive nodes.

`SUBMIT_FUNNEL.md` already measured the penalty on the target RTX 3080 Ti (51-node DAG, ~24 us per
kernel, profiling off):

| Shape | Lanes | Wall time (us) |
| --- | --- | --- |
| Recorded `command_graph`, 1 lane (today's `ChainReplay` shape) | 1 | 1006 |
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
(`LateBindings::replay_words`) and executes `if (last_) last_->wait_and_throw();` before every
step whenever `reads_host_words()` is true (`chain_replay.cpp:410-416`). That causes two
penalties:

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

Replace `in_order` queue recording in `ChainReplay` with `sycl_ext_oneapi_graph`'s explicit graph
building API (`command_graph<graph_state::modifiable>`).

- Allocate one `sycl::ext::oneapi::experimental::node` per `CompiledGraph` node by calling
  `graph.add([&](sycl::handler& h) { ... })` in topological order.
- For every dependency edge `(u, v)` in the compiled DAG (omitting transitive edges already
  implied if the compiler prunes them, or translating `node->predecessors` directly), call
  `graph.make_edge(graph_nodes[u], graph_nodes[v])`.
- Finalize once into `command_graph<graph_state::executable>` and submit via
  `queue.ext_oneapi_graph(exec)` on the device's untimed queue.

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
2. **`DeviceSized` nodes (`emit_device_sized.hpp`).** Lift the refusal in `chain_replay.cpp:266`.
   At record time, `graph.add(...)` captures the capacity-sized kernel reading `*live_count` from
   device memory, identical to its Layer 1 launch shape.
3. **`LateWindow` nodes with `device_count` or `device_base` (`late_window.hpp`).** Lift the
   refusal in `chain_replay.cpp:261-265`. These nodes already launch at fixed `capacity` and read
   their count and base slots inside the kernel.
4. **Refusal boundary stays narrow.** Only native host nodes, uncapturable host task bodies,
   host-swapped `State` rules, and untested backends remain refused from Layer 2.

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
  (`GraphTaskSink::add_pair` / `TaskRecorder::record_pair`) so fixed-count `IndexOps::for_each`
  targets the direct kernel path rather than `Recorder::task`.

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
3. **Hardware verification (Nsight Systems / Nsight Compute):** Confirm a multi-graph matter tick
   issues one batched graph sequence with concurrent kernel overlap inside `CUgraphExec`, zero
   inter-substep `cuStreamSynchronize` stalls, and zero PCIe reads from host-USM count words.

## Owner decisions needed before implementation

1. **Phase 12 recorder seam (Boundary 5):** Should `SushiBLAS::GraphTaskSink` target an existing
   `Recorder::kernel` / raw command-group verb directly, or add a named fixed-command-group helper
   on `SushiRuntime::Recorder`? Recommendation: reuse `Recorder`'s existing `SubmitForm::Fixed`
   command-group path so no redundant public verb is introduced.
2. **Phase 13 `RunBatch` mixed-layer reporting:** When a batch mixes `Replay` and `Chain` plans,
   report `ExecutionLayer::Chain` (the lowest layer used) and record replayed step counts in
   `RunReport`? Recommendation: yes; never over-report `Replay` when any graph ran on `Chain`.
