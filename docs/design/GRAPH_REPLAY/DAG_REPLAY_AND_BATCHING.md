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
  `bindings->device_count`. `ChainReplay` refused every `LateWindow` with a device count or base
  slot, although `late_window.hpp` launches those kernels at a fixed `capacity` and reads the slot on
  the device. Phase 10 records them, the slot read where the predecessor wrote it.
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

Under phase 6, `ChainReplay` stored late-window control values in host-USM words
(`LateBindings::replay_words`) and waited for the step before it whenever the recording read host
words. That caused two penalties, which phase 11 removes:

1. Every work-item of every `LateWindow` kernel dereferenced host-USM pointers across PCIe instead
   of reading device L2/VRAM.
2. Multi-step `run(steps)` drained the entire GPU on the host between every step, eliminating
   back-to-back device pipelining.

### 4. `RunBatch` bypassed Layer 1 and Layer 2

`RunBatch::run_async()` handed every batch to `engine.submit_sequence(sequence)` and reported
`ExecutionLayer::Scheduler`. A multi-graph tick (`Head`, `Lean` repeated `S - 1` times, `Last`,
`Tail`) therefore faced a bad choice, which phase 13 removes: four separate blocking `Graph::run()`
waits on Layer 1, or one `RunBatch` without Layer 1 and Layer 2.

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

### One SYCL context per runtime and platform

A runtime builds its queues in SYCL contexts of its own, one per platform (`PlatformContexts`,
`modules/platform/device`). SYCL would put them in the platform's default context, which every queue of
the process shares, and with it each kernel object: DPC++ keeps one per kernel name, device and context.

A kernel object holds the arguments set last. A launch sets them and starts the kernel under the
kernel's lock, but finalizing a command graph sets them without that lock until
[intel/llvm #23995](https://github.com/intel/llvm/pull/23995), which neither release v7.2.1 nor oneAPI
2026.3 has. Nothing in one runtime keeps a second runtime of the process from launching or recording
the same kernel at that moment. One then runs with the other's arguments, and
nothing reports it. Two runtimes that recorded the same kernel at once on the processor left wrong
sums in 12 of 12 runs (`test_concurrent_replay.cpp`; intel/llvm clang 21, Windows).

The context also states who owns what: the runtime owns its queues and its memory, and USM is valid in
one context. The split therefore stays when every toolchain has the fix. It costs two things. USM does
not pass from one runtime to another, and a kernel is built once per runtime instead of once per
process. That shows on DPC++'s CPU device, which compiles a kernel at its first launch: a test of six
runtimes took 6.3 to 7.4 s there (Windows, two runs), and 1.7 s with `SYCL_CACHE_PERSISTENT=1` and an empty cache. Devices
of one platform keep one context, so a copy between two of them stays one `memcpy`.

A lock around recording and launching was set aside: a task body launches kernels the runtime does not
see, and a body that runs a second runtime would wait for itself.

### Replayable device-sized, late-window, and resolver nodes (phase 10)

Every capacity-launched node whose work-items read live bounds from memory has a fixed ND-range at
record time and belongs in Layer 2:

1. **Late-count resolvers (`emit_late_count_resolver.hpp`).** A resolver kernel that computes
   derived counts purely on the device from device-accessible slots carries `SubmitForm::Fixed`,
   not `SubmitForm::StepBound`. Only a resolver that reads mutable host-only pointers outside the
   parameter slab stays `StepBound`.
2. **`DeviceSized` nodes (`emit_device_sized.hpp`).** Recorded: the recording holds the
   capacity-sized kernel that reads `*live_count` from device memory, as its Layer 1 launch does.
3. **`LateWindow` nodes with `device_count` or `device_base` (`late_window.hpp`).** Recorded: these
   nodes launch at their capacity on every layer and read their count and base slots inside the
   kernel. A node with a slot for one control and a host value for the other reads the slot and the
   word (`Detail::LateWindow::live_range()`).
4. **Refusal boundary stays narrow.** Only native host nodes, task bodies without phase 23's
   promise, host-swapped `State` rules, and untested backends remain refused from Layer 2.

### Device-resident words of a recording (phase 11)

`WindowWords` (`modules/engine/execution/source/window_words.hpp`) keeps the words of one recording's
late-bound nodes, three each, in one block of device memory:

- **One copy a step.** Before a replay the host gathers the enabled flag, count and base of every
  window. When they differ from the values last copied, one `memcpy` goes to the same in-order queue
  ahead of the replay; when they do not, nothing is submitted. A window that stays the same costs the
  host a comparison and no transfer.
- **A ring on the host side only.** The copy leaves from the next of 32 host blocks and the host waits
  for a block's last copy before it writes the block again, so 32 copies may be in flight. The
  device needs one block: the in-order queue runs each copy after the replay before it, which has
  finished reading, and before the replay that needs the new values. A ring of device blocks would
  have needed a recording for each slot, because a recorded kernel keeps the address it captured.
- **Copy outside the graph.** A `memcpy` node at the front of the command graph would have read one
  fixed host block and brought the wait back.
- **Slots of predecessors.** A device slot may lie in device, shared or host memory. The node's
  pointer table binds it on the consuming device like any operand, so the engine side of SushiEngine's
  `require_host_count` is lifted; a planned buffer is refused, since it has no address.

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

A batch runs on the highest layer its plans support (`choose_batch_layers()` in
`modules/surface/api/source/layer_choice.cpp`):

- **In order.** When every plan runs as a chain on one device, no partition times a step and nothing
  of the caller's is called between two steps, `InOrderBatchRun` submits the whole batch to the
  device's untimed in-order queue from the thread that calls `run_async()`. An entry whose graph
  allows a replay and records cleanly submits its recording, several steps a launch when they fit;
  the others submit their chain. The host waits only for the bursts a lane race times.
- **Scheduled.** Any other batch keeps `SchedulerExecutionEngine::submit_sequence()`. A
  `before_each_step()` hook may write what the next step's kernels read, and a provider of a
  `Dynamic` or of a `from_host()` count may read what the step before wrote, so the host has to wait
  before it calls either; the pool's threads can do that while the caller goes on, the calling
  thread cannot. An entry that gives the count a value asks no provider.
- **An entry with counts of its own is chained,** also when its graph allows a replay. The
  resolver of a `LateCount::fixed()` is recorded with the value it held, and one recording serves
  every entry of the graph.
- **One completion.** After the last step the run submits a queue marker, whose event answers
  `BatchRunHandle::ready()`; no step carries an event for it. On AdaptiveCpp an event may advance
  only while a thread waits, so batches stay on the scheduler there. The external semaphore of
  `BB_1_VULKAN_INTEROP.md` phase 2b has no code in this repository, and a batch signals none.
- **Report.** `RunReport::layer` is `Replay` when every step was replayed, `Chain` when some were
  chained and `Scheduler` otherwise. `RunReport::layer_steps` counts the steps of each layer
  (decision 2 below).

Two things change for a caller whose batch now runs in order. `run_async()` returns once every step
is submitted, where it returned after the first; a `cancel()` after that stops nothing, and the
report does not say `cancelled`. An asynchronous device error is found at `wait()`, by when the later
steps have run. An error at submission still starts no later step.

## SOLID seams and boundaries

- **Explicit graph construction** stays inside `ChainReplay` (`modules/engine/execution`),
  behind the same `RecordedChain` abstraction; `ChainRun`, `CompiledGraph` callers, and the public
  `Graph` API do not change.
- **The words of a recording** belong to `WindowWords`, which each recording owns through its
  `ReplayExecutable`; step providers keep writing plain values into `LateBindings` and know of no
  words.
- **`RunBatch` layer dispatch** goes through two interfaces of `modules/surface/api`.
  `StepSubmitter` submits the steps of one plan, with a kind for `ChainRun`, `HostStepRun` and
  `ChainReplay`, and a blocking run and a batch share it. `BatchRun` is the pending run of a batch,
  with a kind for each path above, so `step_run.cpp`, the handle and the check of host accesses name
  no layer.
- **Cross-repo contract:** Phase 12 requires a matching update in `SushiBLAS`
  (`LAYERED_EXECUTION` phase 28: `GraphTaskSink::add_pair` / `TaskRecorder::record_pair`) so
  fixed-count `IndexOps::for_each` targets `Recorder`'s `SubmitForm::Fixed` command-group path
  rather than `Recorder::task`. Phase 11 pairs with SushiEngine lifting `require_host_count` so a
  count buffer in `Residency::Device` sizes a window as it lies.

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
