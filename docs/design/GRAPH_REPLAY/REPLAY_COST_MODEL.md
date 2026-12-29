# Replay cost model

Phases 15 to 19 and 24 of [GRAPH_REPLAY](README.md). This page reads the head-to-head table in
[`BENCHMARKS.md`](../../reference/BENCHMARKS.md), which runs SushiRuntime against Raw CUDA 12.6,
Taskflow 4.1.0 and Kokkos 5.3.99 on Windows. It fits a cost model to that table, separates the
rows no runtime can win from the rows a design wins, and designs the replay that wins them.

## What the table leaves out

The table comes from a harness that is not in the tree, so no row can be run again with
`sr bench`. Its rows are medians of 15 samples with no spread. Whether the 0.4% between
SushiRuntime and Kokkos CUDA Stream on W5 is a difference cannot be read from it.

No SushiRuntime row names layer 2: the W1 rows name layers 0 and 1, and the other rows name none.
`ChainReplay`, built in phases 3 and 6, runs only after `allow_replay(true)`, and no benchmark in
the tree calls it
(`benchmark_graph.cpp`, `benchmark_plan_cycle.cpp`, `benchmark_dynamic_graph.cpp`). That measurement has been
owed since phase 6.

W1 states "100 steps at N = 1" without saying whether that is one `run(100)` or a hundred calls
of `run(1)`. The two differ by the run's fixed cost, and a frame loop pays the second.

The methodology names the GPU and the compilers. Launch-bound rows on Windows also move with the
facts below, which the page does not state; on the test bed they read:

| Fact | Value on the test bed |
| --- | --- |
| CPU | AMD Ryzen 5 7600X, 6 cores, 12 threads |
| Driver and model | NVIDIA 621.40, WDDM |
| Hardware-accelerated GPU scheduling | On (`HwSchMode` = 2) |
| Power plan | High performance |

## A cost model fitted to the table

A least-squares line through each W1 row at N = 16, 256 and 1024 gives the cost one more node
adds to a step:

| Runtime | Added per node (us) | One step at N = 1 (us) |
| --- | ---: | ---: |
| Raw CUDA Graph | 1.00 | 4.30 |
| Taskflow CUDA Graph | 0.99 | 5.10 |
| Kokkos Graph | 1.13 | 4.94 |
| Raw CUDA Stream | 4.84 | 4.74 |
| Kokkos CUDA Stream | 5.48 | 5.54 |
| SushiRuntime layer 1 | 5.35 | 7.63 |
| SushiRuntime layer 0 | 7.97 | 36.98 |

The graph rows do not fit a fixed cost plus a cost per node. Their lines cross zero near N = 0,
yet a one-node step costs 4.3 us. A replayed step costs the larger of two floors: `L`, the time the
host and the driver take to issue one graph launch, and the device time of its nodes in sequence,
about `t_node` = 1.0 us per dependent kernel on this GPU.

```
t_step = max(L, N * t_node)
```

`L` is about 4.3 us for one `cuGraphLaunch` through WDDM here. From N = 16 up the device floor
hides it. Eager submission follows the same rule with every kernel its own launch, and a stream
launch costs more than a graph node: Raw CUDA Stream completes one kernel every 4.84 us, while its
host issues one every 3.0 us.

SushiRuntime layer 1 issues a kernel every 5.35 us, 0.51 us behind raw CUDA. A SYCL submit costs
5 us against 3.0 us for a native launch from one thread ([SUBMIT_FUNNEL.md](SUBMIT_FUNNEL.md)), so
the host sets layer 1's pace. Its N = 1 step costs 2.3 us more than its slope: the step loop's own
work. Layer 0 costs 29 us more, because `run_scheduled` hands every step to a worker and waits.

The other workloads fit the same two floors:

- **W2.** Each graph runtime pays 3.9 to 4.5 us per independent branch (slope over W = 16, 64 and
  256), four times what a dependent node costs in W1. Every branch is a root of the graph, and a
  launch pays the host for each root ([ROOTS_AND_SINKS.md](ROOTS_AND_SINKS.md)). SushiRuntime's
  5.7 us per branch is close to its layer-1 node cost.
- **W3.** The graph runtimes run each diagonal of the wavefront at once: 0.43 us per node at 8x8,
  0.25 at 16x16. SushiRuntime's 6.07 us per node is one kernel after another.
- **W4.** The graph runtimes pay 5.9 to 7.0 us per node to build, instantiate and run, with no
  fixed cost. SushiRuntime's reused plan pays 5.49 us per node and 20 us per rebuild; a full
  rebuild pays 7.05 us per node. A reuse drops the plan's recording (`plan_cache.cpp:263-271`).
- **W5.** Sixteen kernels of about 15 us each put every runtime on the device floor. The 30 us
  between SushiRuntime and Raw CUDA Graph is 1.9 us of launch gap per stage.

## Where each row can go

A recorded graph of opaque dependent kernels costs at least `t_node` per node on the device,
whichever runtime recorded it, and a runtime that runs the caller's kernels unchanged cannot fuse
them. On W1 from N = 16, on W3 and on W5, Raw CUDA Graph sits on that floor and Taskflow is
within 3.3% of it. Against Taskflow those rows can tie and no more. Kokkos Graph pays 1.13 us per
W1 node and 8 to 9% more than raw on W3, so a replay on the floor beats it there by that margin.

The other rows have a lever:

| Row | Lever | Predicted | Taskflow | Kokkos | Phase |
| --- | --- | ---: | ---: | ---: | --- |
| W1, N = 1 | k steps per launch, `max(L / k, N * t_node)` | 1.0 to 1.5 us per step | 5.10 | 4.94 | 18 |
| W1, N = 16 | replay | 1.08 us per node | 1.08 | 1.23 | 16 |
| W1, N from 256 | replay | 1.0 us per node | 0.99 | 1.12 | 16 |
| W2, W = 256 | one lane, or few, in place of W branches | 260 us | 1146 | 1007 | 17 |
| W3 | every useful edge, lanes bounded by cost | 27.4 and 63.8 us | 28.3, 64.0 | 29.5, 69.6 | 9, 17 |
| W4, N = 256 | the recording kept across plan reuse | 1.2 to 2.0 us per node | 5.88 | 6.88 | 19 |
| W5 | replay | 0.240 ms | 0.241 | 0.243 | 16 |

Each prediction is the two floors applied to the table's own constants. None is measured. Phase
15 measures every row, and a phase whose row does not move is withdrawn.

## Phase 15: the comparison in the tree

A scenario benchmark in `applications/benchmarks/graph_runtimes/`, run as
`sr bench graph_runtimes -- <options>`, runs W1 to W5 as `BENCHMARKS.md` defines them. With no
option it runs all five at the table's sizes. The workload, its size, the layer and the call shape
are options. Each row runs on every layer the plan can take: the scheduler (`force_scheduler`),
the chain (`force_chain`) and the replay (`allow_replay(true)`). It runs in two call shapes: one
`run(steps)`, and `steps` calls of `run(1)`.

It writes one CSV: workload, size, the layer `RunReport` named, call shape, median, interquartile
range, 95th percentile and run count. A header holds the machine and the program: CPU, GPU,
driver and driver model, GPU scheduling mode, power plan, SYCL runtime, build type. It also prints
the constants phase 17's probe measures on that machine. W4's `record` variant builds a new plan
every iteration, untimed, and times its first replayed step against its second, which gives a
recording's record-and-finalize time per node against the node count.

The contenders live beside it in `contenders/`, a CMake project of its own that
`sr bench graph_runtimes --contenders` builds with `nvcc`, Kokkos and Taskflow; the runtime links
none of them. Every program lists its rows and the CLI runs each row in a process of its own. Rows
that shared one process measured the GPU in whatever P-state the row before left: after 1.5 s at
13 to 15% load the RTX 3080 Ti drops from P2 to P3 and keeps it, and the next rows ran 1.82 times
slower. A new CUDA context starts in P2 again.

## Phase 16: a lean replayed step

Withdrawn on 2026-12-15 by GRAPH_REPLAY ruling 10: SushiRuntime provides no native CUDA path, and
the target below needs one. Item 1 stays built.

The target was a replayed one-node step within 0.5 us of `L`. Three costs sat on the path:

1. `RecordedSteps::submit` submits without an event, through the toolchain's
   `sycl::ext::oneapi::experimental::execute_graph(queue, graph)`. Built. The one-node replayed step
   took 5.57 us before and 5.10 us after, medians of five runs whose ranges overlap, so no gain is
   claimed. It stays because `RecordedSteps` has one method in place of two.
2. Withdrawn. `run_in_order` stores every node's in-degree each step (`compiled_graph.cpp:125-134`),
   which `ChainRun` and `ChainReplay` never read. Skipping it on those layers moved no row: a
   one-node chained step took 5.89 us with the stores and 6.22 us without, inside the spread of
   five runs. The stores are relaxed and cost nanoseconds.
3. `run_steps` pays a fixed cost once per run (`step_run.cpp:362-424`): `discard_faults`,
   `resync`, two metric snapshots, `fill_run_report`, four profiler counters, `write_run_values`,
   `observe_run`, `measure_partitioned_run` and the coherence horizon. The comparison puts it
   inside the noise. Over four runs a one-node replay took 10.45 to 11.04 us as `run(1)`, against
   10.01 to 10.55 us for raw CUDA Graph's launch and synchronize, and a step inside `run(steps)`
   already pays 0.62 us of that excess: 5.23 us against 4.61. The gap is per step, in the step
   loop, SYCL's `execute_graph` and the adapter's launch.

   A trace of the adapter (`SYCL_UR_TRACE=2`) through `sr bench` shows one
   `urEnqueueCommandBufferExp` per replayed step, with no wait list and no returned event, and no
   other adapter call. VTune's user-mode sampling, attached to a W1 replay row at N = 1, splits the
   step: 4.2 us in `cuGraphLaunch`, as in raw CUDA Graph's row; about 0.5 us in SYCL's
   handler-based graph submit (the handler's construction and destruction, `finalize`, allocation
   and a lock); about 0.1 us in SushiRuntime's step loop, of which `is_cancelled` takes 35 to
   38 ns through three pointers and `rearm` about 25 ns. Both rows wait on the device 16 to 17% of
   the time, so the host paces both. The toolchain offers no graph submit without a handler, and
   ruling 10 rules out a native CUDA path, so the 0.5 us stays and this phase's target of 0.5 us
   above `L` is out of reach. Phase 18 pays it once per launch. The step loops take the engine's
   `CancelSignal` once per run and read it with one load (`layer_steps.cpp`).

   The `run(1)` row moved from 10.2 us on 2026-12-15 to 11.1 on 2026-12-16 (B-239). Three runs of
   the 100-step row the same day gave 10.89, 10.96 and 11.50 us, and three of 20 000 steps gave
   9.86 to 10.27, so the 11.1 is the short row's spread, and the long row matches 2026-12-15.
   Against raw CUDA Graph's 8.76 us at 20 000 steps (Taskflow 8.75, Kokkos 8.93) the gap is about
   1.3 us. VTune's software sampling over 100 000 steps puts 4.98 us of our step in
   `cuGraphLaunch` and 2.03 in `cuStreamSynchronize`, against raw's 3.83 and 4.85: the driver
   takes 7.0 us of ours and 8.7 of raw's, so the gap lies on the host outside it. Of that, 0.62 us
   is heap allocation in SYCL's handler construction and `finalize`, and the rest is the run path
   item 3 lists, no function of it above 4 samples at the 10 ms interval. VTune cannot sample the
   Ryzen 7600X in hardware mode, so no finer split was measured.

## Phase 17: lanes chosen by cost

Phase 9 records the compiled DAG node by node, each node naming its sources as it is added, since
`make_edge` checks for a cycle at every edge.
Recording every edge reproduces what the graph runtimes pay on W2, about 4 us per branch. One lane,
as an in-order queue records it, gives up W3's concurrency. The plan's shape and its kernels' lengths decide
between them, so a planner chooses per plan:

1. **Node cost** `c(v)`: the median device time of `v` from the plan's profiling ledger when a
   timed run left one, otherwise `t_node` per wave of its launched width, a wave being the device's
   resident work-items.
2. **Device constants** `ReplayCosts`, which a probe measures once per device per process. Phase 17
   had one for a lane at launch and one for each further lane a node waits on. Phase 21 replaced
   both with the costs of a root, a sink and an edge ([ROOTS_AND_SINKS.md](ROOTS_AND_SINKS.md)),
   since the join's constant had measured roots.
3. **Schedule**: for each K in 1, 2, 4 up to the plan's width or 128, list-schedule the topological
   order onto K lanes by upward rank (HEFT), with `t_edge` the cost of an edge between lanes and
   zero within one lane. Each schedule becomes the graph it records, and that graph is priced as
   phase 21 says. The smallest price wins; a tie goes to the smaller K. A plan of width 1 takes one
   lane without a probe, and a device whose probe failed takes one lane.
4. **Edges**: within a lane each node follows the one before it. Between lanes an edge `u -> v` is
   kept only when no kept edge already orders `u` before `v`. Each node keeps a vector clock of the
   last position on every lane it is known to follow. Copying a clock and merging one per kept edge
   take K steps each, so pruning costs O((N + E) K).

The plan is computed once, when the plan is recorded. Every hazard of the compiled DAG is an
emitted edge or implied by one, so a schedule is one valid order of the DAG and outputs stay
bit-identical, as phase 9 argues. `LanePlan` holds contiguous arrays: the lane of each node, the
order the nodes are recorded in, and the sources of each node's kept edges by offset.
`RuntimeConfig::replay_lanes` picks `Costed`, the default, `Single` or `EveryEdge`, so a
comparison can replay one plan under each. A device that refuses the node-by-node recording with a
SYCL exception records the plan on one in-order queue.

Phase 17's own constants kept W2 at W = 256 on one lane, 257.4 us against raw CUDA Graph's 999.5,
and put W3 on 5 lanes at 8 x 8 and 8 at 16 x 16, where it replayed in 38.2 and 99.2 us a step
against raw CUDA Graph's 22.4 and 57.8. Phase 20 ([LANE_RACE.md](LANE_RACE.md)) raced that choice
against every edge and one lane on the plan's own steps, which brought W3 to 22.6 and 56.1 us, and
phase 21 found why the choice was wrong.

## Phase 18: several steps per launch

When `L` exceeds a step's device time, a replay pays `L` every step. Recording k copies of the step
into one graph pays it once per k steps. The factor is `k = floor(B / N)` for a node budget `B`,
`RuntimeConfig::replay_launch_nodes`, 16 by default; a plan whose k is under two launches one step
at a time. Ekelund et al. measure their best batch at about 100 nodes on an A100; 16 bounds what
recording the launch of a short-lived plan costs, and a run of many steps may ask for more.
GRAPH_REPLAY's ruling against unrolling came from the finalize time of a large unrolled graph. W4's
`record` variant shows that time with DPC++: 5.74 us per node at 16 nodes, 5.70 at 64, 8.34 at
256 and 20.35 at 1024. With SushiSYCL the same nodes cost 2.87, 2.01, 1.80 and 1.82. A 16-node
launch costs 92 us on the one and 46 on the other, once per plan.

The budget alone sets k. A term `ceil(L / predicted step time)` needs `L` and the step's device
time, which phase 17's probe gives and nothing measures yet. With `L / t_node` about 4.3 on the
test bed, a one-node launch of 16 copies holds 3.7 times `L` of device work. From N = 5 a step's
device time already exceeds `L`, so the k of 2 or 3 the budget gives there moves no row and costs
only its recording and the remainder. The remainder is the price of a large k: a run launches
`floor(steps / k)` unrolled graphs and `steps mod k` single steps, so at N = 1 a run of 31 steps
pays 16 launches where k = 5 would pay 7.

A recording from a `LanePlan` orders copy i + 1 after copy i at each boundary: every root of copy
i + 1 depends on every sink of copy i. The budget keeps that to 64 edges at 16 nodes. The in-order
queue recording orders the copies by itself.

A run takes the unrolled recording only when all of these hold:

- the step count is fixed when the run starts (`StepSync::AtEnd`, as in `run(steps)`), and not in
  `run_for` or a predicate;
- the graph has no hooks, which already make every step wait, and no late-bound window, whose
  copies would read one set of words;
- the run is untimed, as every replay is;
- the run has at least k steps, so a plan whose runs are shorter never records the launch.

The host readies each step of a launch as it readies a step of its own: it advances the States,
runs `before_step` and rearms the plan k times, then submits once. Every node of a replayed plan
is `Fixed` or a late-bound window, and a `Fixed` node submits the same work at every step, so no
copy reads what those calls change. The last `steps mod k` steps replay the one-step recording.
Cancellation is seen between launches. The launches already submitted run to their end, since the host
does not wait between them.

`prepare_launch_steps()` records the launch once per plan and keeps it beside the one-step
recording, in the plan's `ReplayRecordings`, whose `mark_rebound()` the plan cache calls and whose
`clear()` the region composer calls. A recording that throws marks the launch refused and logs once,
and the plan launches one step at a time until it is classified again.

Measured on the test bed, W1 on the replay in `run(steps)` went from 5.26 to 1.19 us per step at
N = 1 and from 1.89 to 1.09 us per node at N = 4; N = 16, one step per launch, stayed in its range
([BENCHMARKS.md](../../reference/BENCHMARKS.md#steps-per-launch-and-recording-cost)).

## Phase 19: a recording that survives plan reuse

Recording and finalizing a reused plan's command graph again at its next replayed run costs 8.34 us
per node at N = 256 in W4's `record` rows with DPC++ and 1.80 with SushiSYCL. On W4 the CUDA graph
runtimes instantiate every iteration; a reused plan need not.

1. A reuse keeps the recordings and marks the chain plan as rebound; the next replayed run settles
   them under the zone `chain.settle` before it submits.
2. Each node carries a `CaptureFingerprint`: the type of its kernel functor always, and the bytes
   of the functor and of its bound kernel pointers when every part is trivially copyable, the
   functor fits in 256 bytes and the pointers in 64. A launch, an untracked launch and a captured
   launch write the bytes; an `add_dynamic` window writes the type only, since its group holds its
   controls by pointer; a range node and a raw command group write none, since their host code
   picks the kernel at submit. Two fingerprints are equal only when both know their bytes and the
   bytes match. When every rebound node's fingerprint equals the recorded one, the recording
   replays as it is, since equal bytes are equal arguments. Padding bytes that differ cost an
   update and never a wrong result.
3. Otherwise, when every node keeps its kernel type, `RefreshableSteps::refresh` records the
   rebound nodes into a modifiable graph with the same lane plan and calls
   `executable_command_graph::update`, which needs the executable finalized with
   `property::graph::updatable` and the device's `aspect::ext_oneapi_graph`. A node whose kernel
   type changed returns false, since a whole-graph update cannot change a kernel.
4. A refresh that returns false or throws drops the recording, and the run records it again.

The replay of an updatable executable against a plain one, and one update against one finalize,
were not measured before the phase was built, so only a plan reused at least once since it was
composed is finalized with `updatable`: its first recording is plain, the first reuse whose
captures changed records it again as updatable, and later ones update it. The benchmark
`Benchmark_ReplayedRebuild` in `tests/surface/profiling` prints the `chain.replay`, `chain.update`
and `chain.finalize` zones that compare them at N = 256.

## Phase 24: a recording that never pays

A plan rebuilt with new captures before every run records, or updates, before every run, and one
replayed step may save less than that. `ReplayPayback` keeps an account per plan: the time its
recordings took against the steps they replayed. The account closes when a reuse leaves a
recording stale. A step saves `N * t_submit` less its replay, `max(L, t_gap + N * t_node)`, where
the probe times `t_submit` as one kernel submitted by itself. Four accounts in a row that saved
less than they cost refuse the plan, and it stays on layer 1 until it is classified again.

Four, since one run of few steps says little of the next. An account a reuse keeps as it is stays
open, so a plan whose captures do not change is never refused. The recordings of a race's later
candidates are not on the account: a race runs on plans that live hundreds of steps.

## Where a replayed rebuild spends its time

`Benchmark_ReplayedRebuild` in `tests/surface/profiling` records W4's chain of 256 nodes again
before every run and splits each run into its zones, the median of 100 runs in microseconds a node
(B-230):

| Case | Run | Plan build | Record | Finalize | Update | Replay and wait |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Rebuilt plan | 11.45 | 2.02 | 1.12 | 6.57 | 0 | 1.51 |
| Reused plan, same captures | 1.08 | 0.04 | 0 | 0 | 0 | 1.03 |
| Reused plan, a changed capture | 3.58 | 0.04 | 1.12 | 0 | 1.18 | 1.08 |

The finalize is the part to cut: 6.57 of a rebuild's 11.45, where adding the 256 nodes costs 1.12
and planning their lanes 0.08. A rebuilt plan has no recording of its own, so cutting the finalize
means keeping recordings by the plan's shape, as phase 19 keeps one across a reuse. The plan build
spends 0.10 of its 2.02 in `plan.compile`. The updated graph replayed and was waited for in 1.08
against the kept one's 1.03, and an update cost 1.18 against the finalize's 6.57.

## Windows

WDDM sets `L`. One launch costs 4.3 us per graph and 4.8 us per stream kernel on the test bed, and
these floors are what replay removes, so the replay phases move Windows rows most. The table holds
no Linux run; phase 15 records the driver model so the two can be compared once one exists.

`WorkerThreads::dispatch_loop` pauses for 100 us (`TimedIdlePause`) after 100 idle rounds with no
event in flight. On Windows the pause lasts until the system tick, 15.6 ms unless another program
asks for a finer one; the comparison records it per row as `sleep_100us_median_us`. A pause made finer, a waitable timer created with
`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`, lasted 513 us on Windows 10 build 19044 and slowed every
layer-0 row, 1.3 to 1.4 times on W1 and 1.6 to 2.6 times on W2 and W3: idle workers that wake
thirty times as often take the cores the busy ones run on. Parking an idle worker on a condition
variable until a push, an arm or a shutdown raises a wake count lost too (B-226). Five runs of the
24 layer-0 rows with the sleep, then five with the park, back to back beside one busy core of
another program, made the park slower on 22 rows: 0.99 to 3.94 times, a median of 1.73, as 149.8
against 589.7 us a step on W2 at W = 16. The sleep arm's median row met the 15.6 ms tick. With the
park every push also signals the idle condition variable; which part of the loss that is was not
split. A local run therefore ends no pause; only a task that comes back from another machine does
(`LAYERED_EXECUTION` phase 34). With that wake in place, five passes of the 24 rows stood against
five before it and the two recorded runs: no row had its quartiles apart and a gap above the one
between two runs of one build. W1 at N = 1 in `run(1)` swings most, because a sample of 100 steps
holds a 15.6 ms pause or none: 34 to 201 us as the median of 101 samples on one build, 48 to 68 in
six runs on a quiet machine, against 40 to 68 before the wake.

## SOLID seams

- `LanePlanner` is the interface of phase 17, with one type per policy: `SingleLanePlanner`,
  the chain's shape and the fallback; `EveryEdgePlanner`, phase 9's; `CostedLanePlanner`;
  `FixedLanePlanner`, a stated lane count (phase 25). A new policy is a new type.
- `ReplayCosts` is a value. `ReplayCostSource` gives it, as `ProbedReplayCosts`; a test hands
  `CostedLanePlanner` its `ReplayCosts` directly.
- `NodeCostSource` gives `c(v)`, as `LedgerNodeCosts` or `WaveNodeCosts`.
- `RecordedSteps` stays the step loop's only view of a recording. `submit` decides whether the
  step needs an event, `steps()` says how many steps one submission runs, and `is_current()`
  whether its nodes still dispatch what it recorded. `QueueRecordedChain` records the chain's order
  k times on an in-order queue; `ExplicitRecordedGraph` records from a `LanePlan` and k copies.
  Both submit through one `ReplayExecutable` and compare through one `RecordedCaptures`.
- `RefreshableSteps` is a second interface holding `refresh`, which returns whether the recording
  now replays the nodes' work. Only `ExplicitRecordedGraph` offers it, and only when it was
  finalized updatable. A reuse keeps a current recording, refreshes one that offers it and drops
  the rest, so the queue kind carries no method it cannot honour.
- The budget is its own unit, `launch_budget`. Chain and replay share one step loop,
  `run_in_order` in `layer_steps.cpp`, over a `StepSubmitter`; `ReplaySubmitter` says how many
  steps of the run's fixed count the next submission takes. `ChainReplay` submits through one
  `submit(steps)`, which picks the step's or the launch's recording; a replay class of its own
  would repeat `ChainReplay`'s queue, device gate, run mark and drain. `ChainRun` is unchanged.
- Phases 16, 18 and 19 write in two modules that LAYERED_EXECUTION owns: `layer_steps.cpp`,
  `node_emitters.hpp` and `plan_cache.cpp` in `modules/surface/api`, and the fingerprint on `Node`
  in `modules/engine/task`. The work that builds each adds its line to LAYERED_EXECUTION.

## Set aside

- **A loop on the device.** A conditional node could run `steps` iterations from one launch, but
  the toolchain's graph extension declares no conditional node.
- **Dynamic parameters and dynamic command groups.** Decision 2 set them aside; phase 19's whole
  graph update needs neither.
- **Kernel fusion.** The runtime runs opaque caller kernels.
- **A native CUDA graph through interop.** Ruled out by GRAPH_REPLAY ruling 10. It is CUDA only
  and bypasses the queue's event model the ledger reads, the reason
  [SUBMIT_FUNNEL.md](SUBMIT_FUNNEL.md) sets aside native submission.
- **Programmatic dependent launch.** It needs compute capability 9.0; the test GPU is 8.6.
- **A table of recordings keyed by shape across graphs.** One cache serves one graph, the reason
  [plan reuse](../LAYERED_EXECUTION/PLAN_REUSE.md) gives for plans.

## Rulings

The owner ruled on 2026-12-15; GRAPH_REPLAY's Solution holds the rulings, numbered 5 to 10. The
comparison's contenders live in the repository beside SushiRuntime's side, the one ruling that
differs from this page's first recommendation.
