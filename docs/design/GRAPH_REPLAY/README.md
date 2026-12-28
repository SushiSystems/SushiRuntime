# SushiRuntime: replaying a graph's device work as one submission

**Status:** Open — phases 1, 4, 10, 11, 13, 21, 22, 25 to be verified
**About:** High-node-count simulation graphs (SushiEngine's CONTINUUM and ECS device pipelines) are launch-bound unless replayed as one submission.
**Modules:** modules/engine/execution

The reductions, the prefix scan and the counting sort this document names are SushiBLAS's;
[the design map](../README.md#names-that-left-the-runtime) says how to read them.

## Problem

SushiEngine's GPU simulation graphs are launch-bound when dispatched node by node. The historical
baseline that exposed the gap was a 129-particle tick issuing 1,484 dispatches through
`API::Graph::run` in 42 ms (24 ms kernel execution) against under 5 ms on the host, with grid sort
accounting for 53 of 67 substep dispatches. The same launch ceiling governs SushiEngine's active
`CONTINUUM` field/particle ticks and device-resident `ECS` chunk sweeps. A bare SYCL probe put a
node near 1.1 us when a recorded graph is replayed, and `Graph::run` cost more than twice the
probe's worst column per node. The numbers are in the spike report.

A graph on the scheduler alone pays for each node and each step:

- `run(steps)` calls each step's hooks, rearms the plan, submits it and blocks the caller until the
  step's DAG has drained, so a run of many steps waits on the host after every one.
- The worker that reaches a node submits it with `depends_on` its sources' events to an out-of-order
  queue. A host-side atomic in-degree decides when a node is ready, and a kernel node is released
  when its last predecessor is submitted
  ([release at submit](../LAYERED_EXECUTION/README.md#release-at-submit)).
- Workers discover completion by polling `event.get_info<command_execution_status>()`.
- Each node costs the host an `EpochGuard` enter and exit, reference-count and in-flight atomics, and
  a push of each successor to a worker's deque.

## Solution

Goals: a graph whose device work can be replayed pays close to the probe's replay cost per node,
on every device SushiRuntime targets; a graph that cannot be replayed still pays no more than the
chain column; `run(steps)` stops waiting on the host between steps where nothing needs it; the
result of every run is bit-identical to today's.

Non-goals: changing any public verb's meaning; kernel-argument update inside a recorded graph
(the spike did not test it and the CPU device reports only limited graph support); multi-device
graphs, which keep today's scheduler.

`HostExecutionEngine`, the engine of a host runtime, runs a plan's nodes as jobs of a
`SeededExecutor` and never replays; the ruling that makes it is LAYERED_EXECUTION ruling 17.

The owner took all four decisions as recommended:

1. **Automatic or opt-in.** Automatic per plan, with a `RuntimeSettings` switch that forces the
   scheduler path for comparison and debugging, and the chosen layer in `RunReport`. The owner's
   later ruling for layer 2 (phase 6) replaces "automatic" there: a graph replays only after
   `allow_replay(true)`, and `RuntimeSettings::force_chain` (`RuntimeConfig::force_chain`) keeps every
   chained plan on layer 1 for comparison.
2. **Capacity-sized ranges with an in-kernel bound.** Yes, only under layer 2. The alternative,
   `command_graph` dynamic parameters, the spike did not test, and the CPU device's limited aspect
   likely excludes it.
3. **Device-side sizing for scan, sort and reduce.** Yes, as its own phase after layers 0 and 1,
   because it changes the primitives' lowering and needs their own bit-equality tests.
4. **Untested backends.** Layer 2 is enabled only on backends the spike or CI has run; Level
   Zero, HIP and native CPU take layer 1 until they have.

On 2026-12-15 the owner ruled on the five decisions of [the cost model page](REPLAY_COST_MODEL.md)
and left the engineering verdicts below them to the work:

5. **The comparison lives in the repository.** Every runtime's side of the head-to-head table,
   Raw CUDA, Taskflow and Kokkos included, is source under `applications/benchmarks/graph_runtimes/`,
   so a reader runs the table with `sr bench graph_runtimes`. The contenders build in a tree of
   their own with `cl` and `nvcc`, the compilers Kokkos was built with.
6. **Steps per launch.** Layer 2 may record k steps per launch for a count-driven run, bounded by
   a node budget; `cancel()` then takes effect at the next launch.
7. **A recording kept across plan reuse.** Equal capture fingerprints keep it; otherwise a
   whole-graph update; otherwise it is dropped as before.
8. **A public lane switch.** `RuntimeConfig::replay_lanes` selects `Costed`, `Single` or
   `EveryEdge`.
9. **The idle pause** is a function of `modules/platform/topology`, beside
   `pin_current_thread_to_core`.

10. **No native CUDA path.** SushiRuntime replays through SYCL's `command_graph` and the queue
    event model alone, never a backend's own graph API; phase 16 is withdrawn and phase 18 pays the
    0.5 us handler cost once per launch.

On 2026-12-17 the owner locked phases 12 and 13:

11. **Direct fixed-kernel seam (phase 12).** `SushiBLAS::GraphTaskSink` uses `Recorder`'s existing
    `SubmitForm::Fixed` command-group path (`SushiBLAS` `LAYERED_EXECUTION` phase 28).
12. **Mixed-layer `RunBatch` (phase 13).** A mixed `Replay`/`Chain` batch reports `ExecutionLayer::Chain`
    with per-layer step counts and attaches Phase 2b `ExternalSemaphoreOp` wait/signal once.

On 2026-12-28 the owner approved these additions to the public interface, each with its old behaviour
as the default:

13. **Settings for experiments (phase 25).** `RuntimeConfig` gains a fixed lane count, a switch for the
    race, the nodes of a launch and leave to replay on an unverified backend. The last is an opt-in
    beside decision 4 and does not change it. `RunReport` gains what was recorded and its times.
14. **A promise for task bodies (phase 23).** `NodeOptions::submits_fixed_work`, off by default, says
    that a body submits the same work at every step.

## Literature review

| Source | Taken | Set aside, and why |
| --- | --- | --- |
| Intel oneAPI DPC++ `sycl_ext_oneapi_graph` specification (explicit graph building API: `command_graph::add`, `make_edge`, `finalize`, `ext_oneapi_graph`) | Explicit node-and-edge graph construction from the compiled DAG so independent nodes run concurrently inside one executable graph submission. | Queue-recording-only capture for multi-lane plans: an in-order queue serialises every lane into a single chain; dynamic graph parameters remain set aside per decision 2. |
| H. Topcuoglu, S. Hariri, M.-Y. Wu, "Performance-effective and low-complexity task scheduling for heterogeneous computing", IEEE TPDS 13(3), 2002 (HEFT) | Upward-rank list scheduling with a cost on each edge between processors; phase 17 schedules onto lanes with the cost of an edge between lanes. | Processors of different speeds: every lane runs on one device. |
| D.-L. Lin, T.-W. Huang, "Efficient GPU Computation Using Task Graph Parallelism", Euro-Par 2021 | Transforming a task graph before it becomes a CUDA graph, balancing the load of each stream and keeping the graph small; phase 17 bounds the lanes a recording uses. | Stream capture: phase 9 adds nodes and edges to a `command_graph` directly. |
| F. Mattern, "Virtual Time and Global States of Distributed Systems", 1989 | Vector clocks; phase 17 keeps one per lane to drop an edge that another edge already implies. | A clock per event: lanes are sequential, so one per lane is enough. |
| H. Hoffman, F. Oh, "Constant Time Launch for Straight-Line CUDA Graphs and Other Performance Enhancements", NVIDIA developer blog, 2024 | The launch of a graph is expected to grow with its root nodes; phase 21 measures the cost of a root and leaves a graph one. | Constant launch time for a straight line as the goal: a line gives up the width of the plan. |
| T. Mytkowicz et al., "Producing Wrong Data Without Doing Anything Obviously Wrong!", ASPLOS 2009; T. Hoefler, R. Belli, "Scientific Benchmarking of Parallel Computing Systems", SC 2015 | A setup drawn at random and the median of its samples; phase 22 draws the order of the race's candidates in every round. | Confidence intervals: a race that needs 6 samples or more of each candidate for one costs the run more than it tells it. |
| A. Faraj, X. Yuan, D. Lowenthal, "STAR-MPI: Self Tuned Adaptive Routines for MPI Collective Operations", ICS 2006 | Watching a choice after it is made, over a window that doubles while the choice holds; phase 22 times the winner again. | Trying every algorithm of a library: phase 21's price leaves three candidates. |
| NVIDIA, "Employing CUDA Graphs in a Dynamic Environment", developer blog | Updating an instantiated graph whose topology is unchanged in place of instantiating it again; phase 19 uses the graph extension's whole-graph update. | A table of graphs keyed across callers: one plan cache serves one graph ([plan reuse](../LAYERED_EXECUTION/PLAN_REUSE.md)). |

## Design

Three layers, each a fallback for the one above.

### Layer 0: every graph, no behaviour change

Remove the per-node allocation by handing `depends_on` a view over `SmallEventVector`'s inline
storage instead of a fresh vector. Measure before and after; this is the cheapest part of the gap
and lands first so the other layers are measured against an honest baseline.

### Layer 1: the in-order chain

At compile time `build_plan()` classifies the plan. A plan is *chainable* when every node is a
`KERNEL` node or a `HOST` node that submits device work, all on one device, and no node reads a
device-written value on the host between nodes. A chainable plan is submitted from the calling
thread, in the compiled topological order, to an in-order queue for that device, with no scheduler
hand-off, no polling and one wait at the end of the run. Every step of `run(steps)` is submitted
back to back; the single wait closes the last step. The scheduler path stays as it is for every
plan that is not chainable.

A run that records no device timing submits through `sycl::ext::oneapi::experimental::submit`, which returns
no event, so the queue tracks none for the nodes in flight; the queue's order carries the
dependency a returned event would, and the run's single wait closes it. A run that records device timing, which is a run while the runtime has an observer, keeps its
per-node events, because the ledger reads their timestamps.

### Layer 1 for a composed plan

A `DynamicGraph` takes layer 1 only when the caller opts in with `allow_chain(true)`; off, its plan
is never classified and runs on the scheduler as before. While on, every composition classifies the
composed plan with the same `classify_chain()` a static plan uses. The composer keeps each node's
in-degree in two parts, intra-region and cross-region, and numbers its nodes from a counter that only
rises, so before classifying it re-arms every node from those two parts and captures the plan's base
state: each node's position becomes its plan index and the baseline counts every predecessor. The
chain's order is then one topological order of the whole composed DAG, edges across regions
included and the completion sentinel left out; `classify_chain()` applies a static plan's rules,
except for unordered task bodies, below. A composition that adds or drops a region classifies again,
a chain an earlier composition classified is emptied when the switch is off or a commit fails
midway, and the profiling rule above holds unchanged.

### Task bodies the dependencies leave unordered

The chain runs every HOST node's body on the calling thread, one after another. Two task bodies that
no path of the plan orders may overlap on the scheduler's workers; on the chain they cannot. The
refusal that guards this came from the distributed worker: in
`DispatchesOverDisjointBuffersAreInFlightTogether` its two dispatches over disjoint buffers meet at a
rendezvous, and run in turn the first body waits for a second that has not started.

Before phase 8, `classify_chain()` refused every plan that held a HOST node and any two nodes no path
orders, so one task body beside two independent kernels kept a plan off the chain. Phase 8 states the
rule as the hazard is: only two HOST nodes that no path orders are a concern. A task body beside
unordered kernels chains, because one host body runs at a time either way and the order of the
kernels on the in-order queue is one the DAG allows. The pairs come from one walk of the
topological order that carries, per node, the set of HOST nodes reaching it, O((nodes + edges) ×
hosts / 64).

For such a pair, disjoint data proves nothing on its own: the worker's two bodies touch disjoint
buffers and still need to overlap. What makes running them in turn safe is the task-body contract,
which says a body waits for nothing and touches only the regions it names
(`api/graph/plumbing/README.md`, add_task). A static `Graph` takes the chain without asking its
caller, so it cannot assume every body keeps that contract, and it keeps the refusal for any such
pair. A `DynamicGraph` takes the chain only after `allow_chain(true)`, and that opt-in also states
that its task bodies keep the contract. Under it the composer classifies with
`UnorderedHostWork::InTurnWhenDisjoint`: an unordered pair chains when both nodes name every byte
they touch, with no untracked region and no live address lists, and share no byte, reads included.
Two bodies that both promise fixed work (ruling 14) chain on a static `Graph` too: a body that only
submits kernels ordered after its dependencies waits for nothing, so running them in turn is safe.
A shared read is safe in principle; it stays on the scheduler until a plan that needs it is
measured.

Splitting the plan, so that the calling thread runs host nodes at their dependency points and the
chain carries the rest, was weighed and not taken. It answers native host work, which is refused for
another reason, and not this refusal: a task node already rides the chain, and the calling thread
would run the two bodies in turn all the same. The decision sits wholly in classification, so
ChainRun, the one event per node of a timed run, and the order layer 2 would record do not change.

### Layer 2: record and replay

A chainable plan whose late-bound values all live in memory is recorded once into a
`sycl::ext::oneapi::experimental::command_graph` at its first replayed run after it is compiled or
composed, finalized, and replayed with
one `queue::ext_oneapi_graph` per step. Recording is attempted, not assumed from the device
aspect: the OpenCL CPU device reports only `ext_oneapi_limited_graph` yet records, finalizes and
replays correctly. Any exception during record or finalize marks the plan layer 1 for its
lifetime and says so once in the log. A replayed step is one submission; `run(steps)` is `steps`
submissions back to back and one wait.

Layer 2 records one step, or k steps within a node budget (phase 18, ruling 6); it never unrolls
past the budget, because a large unrolled graph's finalize is far slower on the GPU.

#### The opt-in and the record's lifetime

Layer 2 is opt-in and off by default, for `Graph` and `DynamicGraph` alike: `allow_replay(true)`,
which both take from their shared step driver, lets a plan that already runs as a chain replay. Off,
nothing changes. A `DynamicGraph` runs as a chain only under `allow_chain(true)`, so it replays only
with both. The opt-in states, as `allow_chain(true)` does for task bodies, that every command group
the caller recorded submits the same work at every step; the runtime cannot read a raw command group
to check it. A move keeps the setting. `RuntimeSettings::force_chain`, set from
`RuntimeConfig::force_chain`, keeps every chained plan on layer 1 whatever its graph allows, so a run
can be compared with its replay.

The step loop picks the layer per run: the scheduler when the plan is not chainable or the runtime
forces the scheduler, layer 1 when the graph did not opt in, the run is timed or `force_chain` is on,
and layer 2 otherwise. The first such run records the plan, not the compile, so a plan that never
replays records nothing. The recording lives on the plan's chain record, in its
`ReplayRecordings`, so a recompile builds a plan without one and every composition, which
classifies the plan again, replaces the chain record and drops it; the next run records once more.
A run of a fixed step count may record several steps as one launch too, which the same events drop
([phase 18](REPLAY_COST_MODEL.md#phase-18-several-steps-per-launch)). A refusal or a failed
recording sets the recordings' refusal, and the plan stays on layer 1 until it is classified
again; it is never retried in between.

The recording runs on a private queue of the plan's device in recording state, so no submission to
the shared in-order queue can be captured. Each node is submitted with the events of the nodes its
lane plan puts before it, and those become the graph's edges; a task body is handed the same events.
A device that refuses such a recording records the plan on a private in-order queue instead, whose
order becomes the edges. The finalized graph is replayed on the untimed in-order queue layer 1 uses,
once per launch. `ChainReplay` (`modules/engine/execution/`) is its own unit beside `ChainRun`; the
step loop is shared by both and the replay adds no branch to `ChainRun`.

#### What a recording refuses

A chainable plan is recorded only when every node's submission is one a recorded graph can keep.
Each node carries a `SubmitForm`, set by the verb that recorded it: a launch, a captured launch and a
raw command group are `Fixed`, and so are a late-count resolver no host provider feeds and a task
body whose caller sets `NodeOptions::submits_fixed_work`; an `add_dynamic` window is `LateWindow`; a
device-sized launch is `DeviceSized`, which records because it launches at its capacity; everything
else is `StepBound`. The first refusal is kept and logged at debug level, as `classify_chain()` logs
its own:

- a task body without that promise, or without `orders_after_dependencies`: the runtime sees neither
  what a body submits nor which events it waits for, and a recording keeps both as they were once
  (phase 23);
- a `StepBound` node, whose command group reads host state that may change between steps: a State
  rule reads the fields the State swaps, and a late-count resolver asks its host providers at submit;
- a late-bound window with a device count or base slot, which phase 10 has still to lift;
- a backend that has not replayed yet, which decision 4 keeps on layer 1 until the spike or CI has:
  CUDA and OpenCL have, and so has the CPU of SushiSYCL, whose backend `is_host_backend()` names.

Native host work never reaches layer 2: it keeps a plan off the chain already. Any exception while
recording or finalizing is logged once as a warning, with the plan's node count and the error, and
the run that met it continues on layer 1.

### Late-bound values under replay

A recorded graph fixes every kernel's ND-range at record time. Today a late-bound count sets the
range at dispatch (`step_machinery.hpp:118-132`), so a recorded graph would replay a stale range.

1. Under layer 2 a late-bound node is recorded at its **capacity** and its kernel reads the live
   count from a host-USM word the step machinery writes before each submission, returning early
   past it. Host-provided counts, bases and enabled flags become such words; the per-step
   resolution pass writes them instead of changing the range. The work above the live count is
   one bounds check per work-item.
2. `sized_from_device` and internal device-sized passes (such as counting sort's digit plan,
   `graph.hpp:1929-2041`) cannot resolve on the host between recorded nodes. Under layer 2 they
   read the live count directly on the device, enabling replay across `CONTINUUM` grid/particle
   sorts and `ECS` dynamic chunk sweeps.

A plan with any node that still needs a host read between nodes is not replayable and runs on
layer 1 or on the scheduler. `before_step`'s delegates still run on the host before each step and
must not read device results, which is today's rule for a host-provided count.

Phase 6 builds item 1 for an `add_dynamic` window and leaves item 2 to the refusal above. While the
recording submits such a node, its `LateBindings::replay_words` points at three host-USM words, and
the window lowers to a launch at capacity whose work-items read the enabled flag, the count and the
base from them; layer 1 never sees the words and keeps its live-range launch. Before each replay
`ChainReplay` copies each window's enabled flag, count and base from its bindings into its words, so
the step machinery and its providers are unchanged. A disabled window returns before its bounds
check, which is what layer 1's skipped node leaves; a window that does not fit records the same
fault layer 1 records on the host.

The words are read when the replay executes, not when it is submitted, so a plan whose recording
reads words waits for the replay before it before writing the next step's words; its steps are one
submission each, but not back to back. A plan without a late-bound window replays its steps back to
back with one wait at the end. One set of words per parity, or the graph extension's dynamic
parameters, would lift the wait; neither is built, and decision 2 already set the dynamic
parameters aside.

### Profiling, events and ordering

A replayed step yields one event, not one per node, so G1's per-dispatch `NodeEventRecord`s
(the g1 node event records design spec in the version history) cannot come from layer 2. A
plan that records device timing runs on layer 1, whose per-node events on an in-order queue are
real. `RunReport` states which layer ran, so a measurement never mixes them silently:
`ExecutionLayer::Replay` names a replayed run, and a timed run of a graph that allows a replay
reports `ExecutionLayer::Chain`. The graph extension's `property::graph::enable_profiling` gives one
span per replay, not one per node, so layer 2 does not use it.

A timed chained submit costs the host more than an untimed one; [the submit funnel
page](SUBMIT_FUNNEL.md#cost-of-a-timed-chained-submit) splits that cost.

Determinism does not change: layers 1 and 2 submit in the compiled topological order, which is one
valid order of the same DAG, and every primitive's result is already defined to be order-free
(`fixed_order_scan.hpp`, the reduction's fixed tile plan).

### The scheduler path under many submitting workers

A plan that stays on the scheduler submits from every worker, and the submissions contend on
locks inside DPC++ and the CUDA driver. [The submit funnel page](SUBMIT_FUNNEL.md) maps those
locks, measures the alternatives and holds the opt-in design phase 7 builds.

With `RuntimeConfig::submit_funnel` on, each device gets one submitting thread on top of the
workers. A worker hands a ready kernel node to it through a lock-free ring and takes the event
back through a lock-free ring of its own, so only that thread enters the device's submission
locks. The queue, the dependencies and the one event per node stay as they are, so outputs and
`NodeEventRecord`s are the same as without the funnel, and `RunReport::funnelled` says that the
funnel submitted a run's kernel nodes. Off, which is the default, the scheduler runs as before.

### High-node-count scaling: explicit-DAG replay, device-sized capture, and batched chains

Phases 1 to 8 leave four bottlenecks ([DAG replay and batching](DAG_REPLAY_AND_BATCHING.md)):

1. **Single-lane serialization.** Recording `ChainReplay` on an `in_order` queue collapses a wide
   DAG into one lane (1006 us vs 195 us for 12 lanes in [SUBMIT_FUNNEL.md](SUBMIT_FUNNEL.md)).
   Phase 9 records the plan's own edges.
2. **Replay refusals.** `ChainReplay` refused device-sized launches, windows with a device slot, the
   resolvers of a primitive, and library kernels wrapped as host tasks. Phases 10 and 12 capture
   capacity-launched nodes and resolvers and route a library's one-kernel task through
   `Recorder::raw_kernel`, a `SubmitForm::Fixed` command group, and phase 23 records a body of
   several kernels that promises fixed work. A window whose count or base lives in a device slot is
   still refused.
3. **Host-USM PCIe reads and stalls.** Phase 11 packs `replay_words` into a ring-slotted device
   parameter slab updated by one coalesced H2D copy, lifting PCIe traffic and inter-step waits.
4. **Scheduler-only `RunBatch`.** Phase 13 runs chainable and replayable batches on Layer 1/2 on
   one device timeline with one completion or Phase 2b semaphore signal.

### Host-only event guard on profiled chains (phase 14)

`ChainRun::record_events` (`modules/engine/execution/source/chain_run.cpp:211`) reads SYCL
profiling timestamps from every node's `sycl::event`, logging `UnreadableEvent` warnings on
`ForceReference` host tasks that return a default-constructed `sycl::event{}`. Phase 14 carries
`bool has_device_event` on `PendingEvent` (set `false` for host-only execution) so `record_events`
records a host-only `NodeEventRecord` directly without querying `get_profiling_info`.

### Replay shaped by measured cost (phases 15 to 25)

A replayed step costs `max(L, N * t_node)`: about 4.3 us to launch one graph through WDDM, against
1.0 us per dependent node. [The cost model page](REPLAY_COST_MODEL.md) holds the fit, the rows no
runtime can win, and the phases that follow from it: the comparison in the tree (15), a replayed step
within 0.5 us of `L` (16, withdrawn by ruling 10), lanes chosen by a HEFT schedule over measured
constants (17), several steps per launch when `L` exceeds a step's device time (18), a recording that
survives plan reuse (19) and an end to recordings that never pay (24). `L` itself grows by 4.1 us for
every root of the graph and 0.7 for every sink, so phase 21 prices a plan by both and closes a wide
one with an idle kernel at either end ([roots and sinks](ROOTS_AND_SINKS.md)). Phases 20 and 22 check
the price by racing the costed, every-edge and one-lane recordings on the plan's own steps ([the lane
race page](LANE_RACE.md)). Phase 25 lets an experiment fix each of these choices.

## Phases

| Id | Phase | State |
| --- | --- | --- |
| 1 | Layer 0: the allocation removal; a benchmark case recording per-node wall cost | built |
| 2 | Layer 1: plan classification, the in-order chain, back-to-back steps. Test: a chainable and a non-chainable plan give bit-identical outputs, and `RunReport` names the layer | verified |
| 3 | Layer 2 for plans without device-sized nodes: record, finalize, replay, fallback on failure. Test: replay equals layer 1 bit for bit over many steps with per-step values changing, and a forced record failure falls back and logs once. Phase 6's opt-in implementation carries it out for both graph kinds | verified |
| 4 | Device-side sizing in scan, sort and reduce so multi-pass sorting and reductions become replayable. Existing bit-equality tests hold on every layer | built |
| 5 | Layer 1 for DynamicGraph as an opt-in: allow_chain(true) makes each composition classify its plan, so a chainable composed plan runs as a chain; off by default, so today's scheduler path is unchanged. Test: a composed plan gives bit-identical outputs on the chain and on the scheduler, and RunReport names the layer | verified |
| 6 | Layer 2 for a graph that opts in with allow_replay(true), Graph or DynamicGraph, off by default: a chainable plan with no device-sized node, no task body, no State rule and no timed run is recorded at its first replayed run after each compile or composition and replayed with one submission per step; add_dynamic windows are recorded at capacity and read host words; a refusal names its reason, any record failure falls back to layer 1 for the plan's lifetime and logs once; RunReport names ExecutionLayer::Replay and RuntimeConfig::force_chain forces layer 1. Test: replay equals layer 1 bit for bit over many steps with a per-step window, for Graph and DynamicGraph | verified |
| 7 | Submit funnel for the scheduler path, opt-in through RuntimeConfig::submit_funnel and off by default: per device, workers push ready kernel nodes into a lock-free ring and one thread submits them with the same queue, dependencies and per-node events (SUBMIT_FUNNEL.md). Test: a wide plan gives bit-identical outputs with the funnel on and off, profiling off and on, and a timed run keeps one NodeEventRecord per node | verified |
| 8 | Layer 1 for a composed plan whose task bodies the dependencies leave unordered: classify_chain() refuses only a pair of HOST nodes no path orders, not every plan with a HOST node and an unordered pair; under allow_chain(true) such a pair chains when both declare every byte they touch and share none, reads included; a static plan keeps the refusal for any such pair. Test: two unordered task bodies over disjoint data in a composed plan run as Chain with the forced scheduler's bytes, two that read one buffer stay on the scheduler, and a static plan's unordered pair stays refused | verified |
| 9 | Explicit-DAG Layer 2 recording: build `ChainReplay`'s `command_graph` via `command_graph::add`, each node naming its sources through `property::node::depends_on`, from the compiled DAG edges instead of linear `in_order` queue capture, keeping queue-recording/Layer 1 fallback on unsupported backends. Test: wide multi-lane DAGs match Scheduler bit for bit and show multi-lane wall-time reduction on CUDA | verified |
| 10 | Replayable device-sized, late-window, and resolver nodes: stamp device-only late-count resolvers `SubmitForm::Fixed` and lift `ChainReplay` refusals for capacity-launched `DeviceSized` and `sized_from_device` `LateWindow` nodes. Test: scan, counting sort, reduce, and `sized_from_device` graphs run on `ExecutionLayer::Replay` with bit-identical outputs across varying live counts. Missing: a window whose count or base lives in a device slot is refused | building |
| 11 | Device-resident ring-slotted parameter slab for `ChainReplay`: pack host-supplied `replay_words` into a contiguous device slab updated by one coalesced H2D copy per step, removing per-warp host-USM PCIe reads, lifting `last_->wait_and_throw()` between steps, and supporting `Residency::Device` count buffers (`require_host_count` lifted on the engine side). Test: multi-step `LateWindow` replay matches Layer 1 bit for bit with one wait per run | planned |
| 12 | Direct `SubmitForm::Fixed` kernel recording path for single-kernel BLAS/consumer dispatches (paired with `SushiBLAS` `LAYERED_EXECUTION` phase 28, ruling 11), removing `ExecutionMode::Host` task wrapping for fixed-count `for_each`. Test: static graphs with independent fixed-count `for_each` nodes stay on Chain/Replay instead of falling back to Scheduler and match bit for bit | verified |
| 13 | Chained and replayed `RunBatch`: run batches whose plans are all chainable on one device through Layer 1 / Layer 2 on one device timeline with one completion signal or Phase 2b `ExternalSemaphoreOp` wait/signal (ruling 12), falling back to Scheduler only when a plan is non-chainable. Test: multi-graph `RunBatch` matches per-graph `run()` bit for bit and reports `ExecutionLayer::Replay` or `Chain` | planned |
| 14 | Host-only event guard in ChainRun::record_events: PendingEvent carries has_device_event so ForceReference tasks record a host span without calling get_profiling_info or logging UnreadableEvent. Done when: a profiled ChainRun containing a ForceReference task emits zero UnreadableEvent warnings and records a valid host span. | verified |
| 15 | The comparison in the tree (REPLAY_COST_MODEL.md): applications/benchmarks/graph_runtimes runs W1 to W5 of BENCHMARKS.md on the scheduler, the chain and the replay, as one run(steps) and as steps calls of run(1), and writes one CSV with median, interquartile range, 95th percentile, the layer RunReport named and the machine. Done when: sr bench graph_runtimes prints every row on CUDA and BENCHMARKS.md carries replay rows from it | verified |
| 16 | A lean replayed step (REPLAY_COST_MODEL.md): event-less execute_graph when no window reads host words, and the step's own cost split by zones and cut where it does nothing for an untimed replay. Done when: phase 15 shows a replayed one-node step within 0.5 us of the graph launch floor L, bytes equal to layer 1 | withdrawn |
| 17 | Lanes chosen by cost (REPLAY_COST_MODEL.md): a LanePlanner with single, every-edge and costed kinds over phase 9's explicit recording, device constants from a replay probe, edges between lanes pruned by per-lane vector clocks. Done when: phase 15 shows W2 at W = 256 in at most half of Raw CUDA Graph's row and W3 within 5% of it, outputs bit-identical to the scheduler | verified |
| 18 | Several steps per launch (REPLAY_COST_MODEL.md): a count-driven, untimed run of a plan with no hooks and no host words replays k recorded steps per launch, k from a node budget B. Done when: phase 15 shows W1 at N = 1 at most 1.5 us per step with bytes equal to layer 1, and a plan with a hook keeps one step per launch | verified |
| 19 | A recording that survives plan reuse (REPLAY_COST_MODEL.md): equal capture fingerprints keep it, otherwise a whole-graph update of an updatable executable, otherwise it is dropped as today. Done when: phase 15 shows W4 reused on replay at most 2.0 us per node at N = 256 with bytes equal, and a reuse with changed captures updates without a finalize | verified |
| 20 | Lanes raced on the plan's own steps (LANE_RACE.md): under ReplayLanes::Costed a plan wider than one node records the costed, every-edge and one-lane plans, runs one untimed and four timed submissions of each after the first one's lead of 8 steps, and keeps the fastest. Done when: phase 15 shows W3 within 5% of Raw CUDA Graph's row at 8 x 8 and 16 x 16, W2 at W = 256 still at most half of it, outputs bit-identical to the scheduler | verified |
| 21 | Launches priced by roots and sinks (ROOTS_AND_SINKS.md): the probe times a root, a sink and an edge each apart, a plan is priced from the graph it records and not from its lane numbers, and an idle kernel is recorded before the roots or after the sinks where it lowers the price. Done when: two lane assignments that give one graph have one price, phase 15 shows W2 at W = 256 in at most 60 us a step, and outputs are bit-identical to the scheduler | building |
| 22 | A race of throughput (LANE_RACE.md): five rounds of bursts of 8 launches in an order drawn at random, the lowest median wins, a candidate far behind leaves early, and a watch races the plan again when its winner's speed changes. Done when: small tests hold the order, the median, the early exit and the second race, and phase 15 shows no W2 or W3 row slower than phase 20's | building |
| 23 | Task bodies that promise fixed work (ruling 14): a body with submits_fixed_work and orders_after_dependencies is recorded, and two of them that no path orders chain. Done when: a graph of such bodies runs as Replay with the chain's bytes, and a body without both promises is refused | verified |
| 24 | A recording that never pays (REPLAY_COST_MODEL.md): four accounts in a row whose recordings cost more than their replays saved keep the plan on layer 1. Done when: a plan rebuilt with new captures before every run stops recording, and one whose captures stay keeps its recording | verified |
| 25 | Settings for experiments (ruling 13): a fixed lane count, no race, the nodes of a launch and an unverified backend in RuntimeConfig, the recording and its predicted and measured step in RunReport::replay, and the same as options and columns of the comparison. Done when: sr bench graph_runtimes with --layout all writes a row per layout with those columns | building |

Each phase ends with the spike's table re-measured through `Graph::run` on every device the
machine has, so the gain is shown, not assumed. Phases 1, 2 and 4 have not had that measurement.

### Work

<!-- work:begin -->
No open work.
<!-- work:end -->

## Open questions

- What does `Graph::run` cost per node on each device after phases 1, 2 and 4, and across 16 to 1024
  nodes after phases 10 to 13?
- What do a root and a sink cost on Linux, and on an AMD or an Intel device? Phase 21's numbers are
  from one Windows machine.