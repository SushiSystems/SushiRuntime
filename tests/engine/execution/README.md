# execution tests

The tests of the `execution` module, mirroring `modules/engine/execution/`.
`tests/engine/execution/CMakeLists.txt` builds them into `sr_execution_test_objects`, linked into `sr_engine_tests` and
`sr_execution_benchmarks`, built under `SR_BUILD_BENCHMARKS`. `sr test` runs them with the rest;
`sr run sr_engine_tests -- --gtest_filter='<pattern>'` runs one program alone.

A benchmark is a `Benchmark_` suite. It prints its figures and passes or fails nothing about
speed or correctness; `sr bench` runs it. The correctness promises live in the sized tests of
`test_*.cpp`.

Three design documents are cited by path in the sections that came from the integration tests:

- `docs/design/GRAPH_REPLAY/README.md`, the replay layers and their phases.
- `docs/design/SIMULATION_ENGINE_SUBSTRATE_PLAN/`, the work packages, phases 1 to 8, and their
  numbered sections.
- `docs/design/ENGINE_BACKBONE_REFACTOR/`, the backbone items, phases 1 to 9.

A section is named after a test file, and a subsection after the test, helper or topic it describes.
Test prefixes and the device fixture follow `tests/engine/scheduler/README.md`.

## compile_execution_log_category.cpp

The file includes `execution_log_category.hpp` alone, so the header carries every include it needs.
The header holds one constant, which has no behaviour of its own to test.

## compile_lane_planner.cpp, compile_node_cost_source.cpp, compile_replay_cost_source.cpp and compile_replay_costs.cpp

Each file includes one header alone, so the header carries every include it needs. `LanePlanner`,
`NodeCostSource` and `ReplayCostSource` are interfaces and `ReplayCosts` is a plain value; their
behaviour is tested through the types that implement or read them.

## benchmark_runtime_context.cpp

This is the benchmark behind section E, item 7 of
the g1 node event records design spec in the version history. That item decided
F2: a second, lazily built profiling queue per device, instead of always profiling and
filtering afterwards. The measured delta was about 24 microseconds per submission on an
RTX 3080 Ti under CUDA.

The warm-up round is untimed so that the first submission's driver and JIT costs reach neither
queue's timed rounds. The queue that goes first alternates each round, so a systematic drift,
thermal or driver warm-up, does not always favour the same queue.

The benchmark measures CPU and GPU concurrency. Two kernels dispatched without a wait between
them run together, so the wall time approaches `max(T_cpu, T_gpu)` instead of the serial sum.
Overlap only shows when the two run times are comparable, so the GPU iteration count is
calibrated to the CPU kernel first. The figure covers device queue overlap only: the scheduler
and the host-to-device and device-to-host transfers are outside it.

`best_of` keeps the fastest of several runs, which strips scheduling and operating system
noise from the timing.

`launch_heavy` runs a non-linear recurrence, `acc = sin(acc) * 1.0000001 + 0.5`, once per
iteration. A linear body would let the compiler collapse the loop, and the kernel would stop
scaling with `iters`.

The suite is `Benchmark_AsyncOverlap`. It prints the speedup and sets no bar. A speedup near
1.0x means the work serialized; `CUDA_LAUNCH_BLOCKING=1` makes every launch synchronous and
shows up that way. Under WSL2 the CUDA backend adds dispatch latency, which lowers the figure
even while the devices overlap.

The suite `Benchmark_ProfilingQueue` is the one named above. Its equal-result check is held by
`Medium_ProfilingQueue.USMFromThePlainQueueIsUsableOnTheProfilingQueue` in `test_runtime_context.cpp`.

## benchmark_scheduler_execution_engine.cpp

The file closes two gaps: how `TaskGraph::compile()` scales with graph size, and whether
overlapping host-to-device and device-to-host transfers with compute helps. Both live in
`Benchmark_GraphCompile`. The transfer test does identical work on each side and prints whether
each result matches the host reference, within the rounding bound `tolerance.hpp` of the sushicore package
derives from the `expected()` recurrence. It sets no bar, because real overlap needs a discrete GPU
with copy engines. That a compiled graph has roots is held by the `Small_TaskGraphTest` tests of
`test_scheduler_execution_engine.cpp`.

`min_compile_us` uses a rolling set of 16 buffers so that consecutive tasks form real
dependencies, which is what exercises the dependency tracker.

`Benchmark_SchedulerDispatch` measures dispatch overhead per task. Both sides do the same work,
one relaxed atomic increment, so the only difference is the path: inline in a tight loop, which
is the floor, or wrapped in a task and run through the work-stealing scheduler. The delta is the
amortized cost of submit, steal and dispatch. It reports the delta and sets no bar. That the
scheduler runs every task it is given is held by `Medium_SchedulerIntegration.ExecutesExactlySubmitted`
in `tests/engine/scheduler/test_task_scheduler.cpp`.

`Benchmark_StealLocality` is a real-hardware benchmark for NUMA-aware hierarchical stealing. It
drives the scheduler with a large batch of host tasks and reports throughput and the split
between local and remote steals. Locality exists only across real NUMA nodes, so it skips on a
single-node machine; `Medium_NumaStealTest` holds the logic check.

`Benchmark_StealNumaEffect` compares NUMA-aware with NUMA-blind stealing on the same hardware.
One workload runs once on the real, flat topology and once on a synthetic two-node topology, and
the suite reports both throughputs and the aware side's steal split. On a UMA machine, single
socket or WSL, there is no real speedup to claim.

The steal split is gathered while the workload is timed, so it reflects locality only when the
cores sit on separate NUMA nodes. On a single-socket machine the two synthetic nodes share one
set of cores, and OpenMP and runtime worker threads contending for them drag the local
fraction down; 0.46 to 0.48 was observed. `Medium_NumaStealTest` verifies the locality
ordering deterministically.

`Benchmark_WideFanout` is the gate benchmark for the deque-steal fast path, audit steal-1, and the global quiescence
counter, audit sched-1. It profiles them in the substrate's characteristic shape: many small
steps, not one long sustained stream. Each step submits a modest batch of independent tasks
and drains to quiescence. The tail of every step is where workers spin idle, stealing from
empty peers, and steal-1 removes a `std::memory_order_seq_cst` fence from each empty attempt. It is also where
`inflight_` and the shared counters are hammered, which is the contention sched-1 targets.

The benchmark reports drain latency per step and nanoseconds per task. That isolates the fixed
overhead per step that dominates the substrate, and complements the single sustained stream of
`Benchmark_SchedulerDispatch`. Attributing steal-1's fence removal and sched-1's line
contention in full needs hardware counters, `perf stat` and `perf c2c`. This benchmark is the
portable measure of throughput and latency, and the harness those counters attach to. That a
scheduler armed once runs every task of each step it is handed is held by
`Small_SchedulerSteps.EachStepRunsAllOfItsTasksOnTheArmedScheduler` in
`test_scheduler_execution_engine.cpp`.

## test_execution_engine.cpp

The file covers `ExecutionEngine::run_in_progress()`: false on the interface default, true
while a run is in flight, false once the run has been collected, whether it succeeded or threw.
No test reads a clock. Where a run must still be in flight at the check, its host task waits on a
`std::promise` the test fulfils afterwards.

### `MinimalEngine`

An engine that implements only the pure members: `execute()`, `submit()`, `complete()`,
`shutdown()` and `cancel_signal()`. `Small_RunInProgress.TheInterfaceDefaultReportsNoRun` reads the interface's default
through it.

### `ABlockingRunIsInProgressUntilExecuteReturns`

The run's one host node asks the engine on a host context and stores the answer, which must be true; after
`execute()` returns the answer is false.

### `AnAsynchronousRunIsInProgressUntilCompleteReturns`

The answer is true between `submit()` and `complete()` and false after. The node cannot run
before the first check, because `submit()` runs nothing until `complete()` drains the executor.

### `ABlockingRunWhoseTaskThrowsReturnsKernelFailed` and `AnAsynchronousRunWhoseTaskThrowsReturnsKernelFailedFromComplete`

A task that throws ends a blocking run and an asynchronous one. `execute()` and `complete()` return
`KernelFailed`, `execute()` with the task's text in the message, and the answer is false after each.

### `HostEngineTests`

`Small_HostExecutionEngine` runs on the engine of a host context, `TestSupport::make_host_context()`
(`tests/support/host_context.hpp`), through the `ExecutionEngine` port; the engine's class lives in the
module's `source/`. The cases check a diamond's order, one seed's replay of unordered nodes, that
`submit()` runs nothing until `complete()`, a refused second submit, a throwing node that skips its
successor, `Unsupported` for a command group with no host form, the host form run in its place, a
cancel that skips the nodes not yet run, a cancel signal that turns on at `cancel()` and off at
`reset_cancellation()`, and a sequence of three plans of 1, 2 and 1 steps that is one
pending run: a `submit()` during it is refused, and one `complete()` leaves the labels `1, 2, 2, 3`.

### `HostEngineDeviceWindowTests`

The engine of a host context made with `guard_device_memory`, over one int of the context's Device
USM. `Small_HostEngineDeviceWindow.AKernelHostFormWritesGuardedDeviceMemory` runs a kernel node whose
host form stores 7 in the int; the run succeeds and the int reads 7 inside a `DeviceAccessScope`.
`Medium_HostEngineDeviceWindowDeathTest.ANativeHostNodeThatReadsGuardedDeviceMemoryFaults` runs a
native host node that reads the int, and the run faults.

### `Medium_ChainedRunInProgress`

The fixture compiles one kernel over shared USM that the context allocated on device 0 and classifies
the plan; the plan must come out chainable, and a plan left on the scheduler fails the test.
`AChainedRunIsInProgressUntilFinishReturns` and `AnAbandonedChainedRunLeavesNothingShowing` check the
two ends of a `ChainRun` over a real engine: `finish()`, and the destructor of a run that never
finished. How nested runs count is `RunMarker`'s, and runs small in `test_run_marker.cpp`.

## test_run_marker.cpp

Small. `RunMarker` on its own: a fresh marker shows no run; a chained run shows until it ends; a
scheduled run inside a chained run, or the end of one of two chained runs, leaves the other showing;
a second scheduled run is refused; an idle change is taken only from an idle marker and is no run.

## compile_offload_host.cpp

Compiles `offload_host.hpp` alone. `OffloadHost` holds no logic of its own; the scheduler engine's
offload tests and `RuntimeContext::install_offload()` cover what it carries.

## compile_part_kernel_host.cpp

Compiles `part_kernel_host.hpp` alone. `PartKernelHost` holds no logic of its own; the split run of
`test_graph_partition.cpp`, through `AdvancedControls::install_part_kernels()`, covers what it carries.

## compile_remote_part_host.cpp

Compiles `remote_part_host.hpp` alone. `RemotePartHost` holds no logic of its own; `Cluster::attach()`
installs a runner through `RuntimeContext::install_remote_parts()`, and the runner's own tests cover what
it carries.

## compile_host_reachable_memory.cpp

Compiles `host_reachable_memory.hpp` alone. The port holds no logic; `test_host_step_plan.cpp`
passes it a table of its own.

## test_host_step_plan.cpp

Small. `host_step_refusal()` over plans built by hand with `TaskGraph` and a `TableReachableMemory`
the test fills: nodes with host forms on recorded memory are accepted, and a native host node is
accepted whatever it names. A node with no host form, a node on memory the table does not hold, a
node that names no region, an offload candidate and an empty plan are each refused.

## test_host_step_run.cpp

Small. `HostStepRun` on a host context from `TestSupport::make_host_context()`, over plans whose
nodes append a digit to one cell, so the cell spells the order they ran in. Three dependent nodes
give 123; a second step after a re-arm runs again; a disabled late-bound node runs nothing and
frees its successor; a node whose host form throws ends the step with an error that carries the
message, and its successor never runs. On a context made with `guard_device_memory`, a kernel's
host form writes a digit into an int of Device USM during the step.

## test_runtime_context.cpp

`Small_RuntimeContextCollector` covers the collector a `RuntimeContext` records into: a context built with
none reports the process-wide one, and a host context built over a `SushiProfiler::Collector` on a
`ManualTickSource` shows the `wait.queues` zone of its device set in that collector, stamped by the manual
clock. The zone is a level 2 zone, so the case skips when the build compiles fewer levels.

`Small_RuntimeContextDeviceGuard` checks that a host context has a `device_access_gate()` when it is
made with `guard_device_memory` and none when it is not. `Medium_RuntimeContextDeviceGuard` hands
`create()` a provider that lists one GPU node with the guard on; the create is refused with
`Unsupported` and a message that names `guard_device_memory`.

`Medium_RuntimeContextTransferCost` covers `transfer_cost()`: with no profile file, or a path where no
file is, a copy costs its bytes; with a profile file it costs the path's latency plus its bytes over
the path's bandwidth; and a file that cannot be read refuses the create with `InvalidArgument`.

`Medium_RuntimeContextWorkSharing` covers `set_work_sharing()`: a context with no profile file starts
with sharing off and its registry is not active; on a CPU-only context with no file, turning `Time` on
seeds the store with a probe-measured profile of the first device and the registry becomes active.

The rest of the file covers the profiling queue of `RuntimeContext::devices()`, sections A and F2 of
the g1 node event records design spec in the version history, built as task 3 of
the g1 node event records plan spec in the version history. A profiled node needs the
SYCL `command_start` and `command_end` times, which only a queue built with
`enable_profiling` exposes. The plain queue that `devices().queue(index)` returns must stay
unchanged for every existing consumer. The medium cases run on the program's one device context,
`TestSupport::ContextEnvironment`; no body builds a context of its own. That a profiling queue is
built only when asked for is a promise of `DeviceQueueSet`, tested in `tests/platform/device/`.

### `ProfilingQueueAddsThePropertyAndSharesTheContext`

The plain queue carries no
`enable_profiling` property and the profiling queue carries it once built. The two share one
`sycl::context`, so USM allocated through the plain queue stays legally accessible from the
profiling queue.

### `TheProfilingFlavourIsNotThePlainQueue`

The plain queue carries no `enable_profiling` property, so a request for the profiling flavour returns a
second queue and never the plain queue handle.

### `USMFromThePlainQueueIsUsableOnTheProfilingQueue`

A kernel dispatched on the profiling queue correctly dereferences a USM allocation made through the
context of the plain queue. The shared context is usable, not only reported.

`Medium_InvalidNUMAQueue` and `Small_InvalidNUMAAllocation` cover the queue a NUMA ID routes to and the
device an allocation of `memory()` lands on: the context degrades without failing on an id no node has.
The queue test runs one row for 999 and one for -5. `Medium_AlignedAllocation` is one row per kind,
alignment and byte count; a shared row skips where the toolchain's aligned shared allocation ignores the
alignment, which the fixture probes before the body runs. `Small_AlignedRecording` is one row per kind
and releases each block on its device with no ERROR. Discovery and NUMA
mapping alone are tested in `tests/platform/topology/`.

`Large_RuntimeContextNvidia` validates that an NVIDIA GPU is discovered through the CUDA SYCL backend and
mapped to a NUMA node by hwloc. Its fixture skips when there is no CUDA device. The NUMA mapping test
skips only under WSL, which gives hwloc no PCI devices and shows itself in `WSL_DISTRO_NAME`; on Windows it never skips.

The injectable topology abstraction, `TopologyProvider` and `NUMADistanceModel`, is tested small in
`tests/platform/topology/test_topology_view.cpp`, and the NUMA routes in
`tests/platform/device/test_numa_route_table.cpp`.
`Small_RuntimeContextTopology.AProviderListingNoDeviceIsRefusedNamingTheFilter` hands `create()` a provider
that lists no node and reads the `Unsupported` error and the filter it names, so no device is needed.

`RuntimeContext::shutdown()` must stop the installed offload coordinator before the engine stops
the worker pool, as the destructor does. A coordinator returns the nodes it still holds through the
sink inside `stop()`, and a pool that has already joined its workers would never run them. The test
names `RuntimeContext`, an execution header, so it is here and not beside the scheduler tests of
the seam in `tests/engine/scheduler/test_task_scheduler.cpp`.

### `PoolProbingCoordinator`

In its first `stop()` the fake hands a probe node to the sink's `resubmit()` and returns. The probe was never accepted by `try_offload()`; the fake adds the
one reference `resubmit()` consumes. A later `stop()` only counts the call.

### `AHostContextRunsNoOffload`

Small: a host context answers false to `runs_offload()`, which `Cluster::attach()` reads.

### `ShutdownStopsCoordinatorBeforeEngine`

Medium, on a context over the program's devices. The stop count is 1 after `shutdown()` and the
probe has run, which only a pool that had not stopped can do. The
count is 2 after the context is destroyed: the destructor stops the coordinator again, which
`OffloadCoordinator::stop()` allows.

### Observer wiring

`Small_RuntimeContextObservers` keeps the one test of the context's wiring. The gate and delivery rules
are tested on `RunObserverRegistry`, which the context owns, in `test_run_observer_registry.cpp`.

| Test | What it proves |
| --- | --- |
| `Small_RuntimeContextObservers.AnAddedObserverHearsRunsUntilItIsRemoved` | An observer added to the context hears the runs it delivers, the context wants timing while it is added, and removing it ends both. |

## test_scheduler_execution_engine.cpp

CPU work and GPU work dispatched through independent per-device queues must run concurrently and
without a race. These tests assert correctness only. The benchmark suite measures the speedup from
the overlap (`Benchmark_AsyncOverlap`). Each `Medium_` body runs on the program's one device context,
`TestSupport::ContextEnvironment::context()`, and builds none of its own.

### `CPUAndGPUVectorAddsBothProduceTheirSums`

The test submits to the GPU queue and then to the CPU queue without waiting on the GPU, and each half
must produce its sum. The fixture `Large_AsyncExecutionTest` skips on a machine without both devices.

### `AsyncDispatchDoesNotBlock`

A host task that waits on a gate goes to the GPU queue. It cannot finish before the gate opens, so an
event that is not complete when `submit()` returns shows that `submit()` did not wait for it.

The file exercises the device-kernel path. `add_node(TaskWork, reads, writes)` hands the engine a
raw `void(sycl::handler&)` body, so the engine owns the submission, the queue choice and the event
wiring. The graph is a diamond:

```
       init (write A)
        /          \
  doubleA          incA      (both read A -> parallel readers)
  (A->B)            (A->C)
        \          /
       combine (read B,C -> write D)
```

With `A[i] = i` the invariant is `D[i] = 2*A[i] + (A[i] + 1) = 3i + 1`.

The file combines the work-stealing scheduler, mixed host and device tasks, and concurrent device
execution through the full path from `TaskGraph` through `SchedulerExecutionEngine` to `TaskScheduler`. Many
independent chains of a host task, a device kernel and a host task run at once.

Shared USM is bound to a context: a buffer allocated on the queue of one device is not valid on the
queue of another. Each chain therefore pins its allocation and its kernel to the same explicit
device queue, and a chain is either all device or all host.

### `ManyChainsHostDeviceHost`

The test uses one explicit queue per device. It iterates the deduplicated queue set of `context` and not
`sycl::device::get_devices()`. The SYCL list can hold more devices than `context` exposes, for example
the duplicate OpenMP host device of AdaptiveCpp, so indexing `devices().queue()` by the raw SYCL
list overruns it and fails with "Queue index out of bounds".

### `ASequenceAdvancesWithNoCallerPolling`

Three plans each store their label in one atomic. The test waits, at most five seconds, for label 3
before it calls `complete()`, so the scheduler's drain call, not the caller, started plans 2 and 3.

### `ASequenceRunsItsPlansInListOrderUnderOneComplete`

The scheduler engine's form of the host engine's sequence test: three plans of one native node, run
1, 2 and 1 steps by `submit_sequence()`, are one pending run that refuses a `submit()`, and one
`complete()` leaves the labels `1, 2, 2, 3`.

### `MultiStageChain`

Both buffers are pinned to one device so that they share a context. The `Reduce` task touches `data`
and `sum` together, and the co-location guard requires the buffers of a task to live on one device.
`devices().device_for_numa(numa)` round-robins across the devices of a NUMA node, which would
scatter the two buffers across contexts on a host with several devices. A `USMRequest` with device
index 0 fixes the device.

The file pins the rule `CompiledGraph::rearm` states: a replayed plan reads what the host wrote
between two executions. One kernel reads a word and writes it plus one. The plan is compiled
once and replayed eight times; before each replay the host writes the word, and the output must
follow. `Medium_ReplayHostWrite` has one row for a word in Shared USM and one for a word in Host USM, each
replayed on every device queue of the context that takes shared memory, since the output word is shared.

### `Small_SchedulerSteps`

One scheduler over a host context, its rounds on a `SeededExecutor`, is armed once and handed
three steps of 32 counting host nodes. After each step drains,
the counter holds the tasks of every step so far. Each step settles the executor, then waits on the scheduler's
quiescence latch, not on a clock.

### `Large_TaskSchedulerStress`

Four scale tests moved here from the benchmark file, since they measure nothing: one million
tasks submitted at once, eight producer threads submitting together, 500 rounds of arming and
stopping a scheduler with tasks in flight, and a high-priority task submitted behind 50 low-priority
ones. The first two and the last wait on `wait_quiescent()`, not on a clock. The rounds test asserts
that every round ran all 1000 of its tasks, since `stop()` drains.

## test_chain_plan.cpp

The file tests classify_chain() on `InMemoryPlacementMemory`: a one-device kernel chain, and the
nodes that keep a plan off the chain. No test makes a context or a device.

| Test | What it proves |
| --- | --- |
| `Small_ChainPlan.KernelsOnOneDeviceChainInOrder` | Two kernels on one device's memory chain in order. |
| `Small_ChainPlan.TheChainTakesTheQueueOfTheDeviceThatOwnsTheMemory` | The chain submits to the device that owns the nodes' memory, here device 1. |
| `Small_ChainPlan.KernelsOnTwoDevicesKeepThePlanOff` | Nodes on the memory of two devices keep the plan off the chain. |
| `Small_ChainPlan.AHostNodeKeepsThePlanOff` | A host node keeps the plan off the chain. |
| `Small_ChainPlan.ForeignMemoryKeepsThePlanOff` | A node on memory no device owns keeps the plan off the chain. |
| `Small_ChainPlan.AnEmptyPlanIsNotChainable` | An empty plan is not chainable. |
| `Small_ChainPlan.ATaskUnorderedOnlyWithAKernelChains` | A task node that only a kernel leaves unordered chains under the default rule. |
| `Small_ChainPlan.TwoOrderedTasksChainInOrder` | Two task nodes the plan orders chain in that order under the default rule. |
| `Small_ChainPlan.TwoUnorderedTasksStayOffWithoutTheOptIn` | Two unordered task nodes over disjoint data stay off the chain under `UnorderedHostWork::Refused`, and the refusal names the unordered host work. |
| `Small_ChainPlan.TwoUnorderedTasksOverDisjointDataChainUnderTheOptIn` | The same two nodes chain under `UnorderedHostWork::InTurnWhenDisjoint`. |
| `Small_ChainPlan.TwoUnorderedTasksReadingOneRegionStayOffUnderTheOptIn` | Two unordered task nodes that read one region stay off the chain under `InTurnWhenDisjoint`. |
| `Small_ChainPlan.TwoUnorderedTasksThatOnlySubmitChainWithoutTheOptIn` | Two unordered task nodes that read one region and promise fixed work chain under `UnorderedHostWork::Refused`. |

## test_chain_replay.cpp

The file tests replay_refusal() on plans whose nodes the test chains by hand; it records nothing.

| Test | What it proves |
| --- | --- |
| `Small_ChainReplay.APlanOffTheChainIsRefused` | A plan that was not classified as a chain is refused as such. |
| `Small_ChainReplay.AFixedKernelRecords` | A chain of `SubmitForm::Fixed` kernels is not refused. |
| `Small_ChainReplay.ADeviceSizedKernelRecords` | A `DeviceSized` kernel is not refused, since it launches at its capacity. |
| `Small_ChainReplay.AStepBoundKernelIsRefused` | A `StepBound` kernel is refused for reading host state at submit. |
| `Small_ChainReplay.ATaskBodyIsRefused` | A task body that does not promise fixed work is refused. |
| `Small_ChainReplay.ATaskBodyThatMayIgnoreItsEventsIsRefused` | A body that promises fixed work and not to follow the events it is handed is refused. |
| `Small_ChainReplay.ATaskBodyThatSubmitsFixedWorkRecords` | A body that promises both is not refused. |
| `Medium_ChainReplay.APlanWhoseReplayFailedReplaysNoMore` | A recording whose launch throws returns the error from submit(), and once the run is destroyed the plan holds no recording and prepare_replay() returns false. |
| `Medium_ChainReplay.TheCPUOfSushiSYCLReplays` | On SushiSYCL, replays_on() admits the CPU device. |

## test_launch_budget.cpp

The file tests launch_steps() under a budget of 16 nodes.

| Test | What it proves |
| --- | --- |
| `Small_LaunchBudget.AOneNodeChainTakesTheBudgetInSteps` | A one-node chain runs 16 steps a launch. |
| `Small_LaunchBudget.AThreeNodeChainTakesTheCopiesThatFitWhole` | A three-node chain runs five. |
| `Small_LaunchBudget.AChainOfHalfTheBudgetTakesTwoSteps` | A chain of half the budget runs two. |
| `Small_LaunchBudget.AChainOverHalfTheBudgetTakesOneStep` | A chain one node over half the budget runs one. |
| `Small_LaunchBudget.ALateWindowTakesOneStep` | A chain with a late window runs one, since its copies would share its words. |
| `Small_LaunchBudget.ABudgetOfNoNodeTakesOneStep` | A budget of no node runs one. |

## test_chain_run.cpp

The file tests ChainRun: each step submits the whole chain in order, and finish() drains it.

| Test | What it proves |
| --- | --- |
| `Medium_ChainRun.EachStepRunsTheWholeChain` | Each step runs its add-one node before its times-three node: two steps give 3, then 12, which no other order gives. |
| `Medium_ChainRun.WaitReturnsAfterTheStep` | wait() returns once the submitted step is done. |
| `Medium_ChainRun.ProfiledHostOnlyTaskRecordsHostSpanWithoutUnreadableEventDrop` | A profiled host-only task gives a host span and no `UnreadableEvent` drop. |

## test_chained_run_mark.cpp

The file tests ChainedRunMark, which marks a chained or replayed run in progress on an engine.

| Test | What it proves |
| --- | --- |
| `Small_ChainedRunMark.MarksTheRunFromItsMakingToItsEnd` | A mark begins a chained run when made and ends it when destroyed. |
| `Small_ChainedRunMark.ARunReleasedEarlyEndsOnce` | A released mark ends the run once, neither again on a second release nor at its end. |

## test_runtime_settings.cpp

The file tests RuntimeSettings: the pool settings it hands the scheduler.

| Test | What it proves |
| --- | --- |
| `Small_RuntimeSettings.UntouchedSettingsAskThePoolForOneWorkerPerCorePinned` | Settings nobody touched ask the pool for one worker per core, from core 0, pinned. |
| `Small_RuntimeSettings.ThePoolSettingsCarryThePoolFields` | The pool settings carry the three fields of the pool, unchanged. |

## test_dropped_dispatches.cpp

The one line a run logs for the dispatches it left out of its timing.

| Test | What it proves |
| --- | --- |
| `Small_DroppedDispatches.LogsNothingWhenNoneWasLost` | A run that lost nothing logs nothing. |
| `Small_DroppedDispatches.LogsOneLineNamingEachCause` | A run that lost dispatches logs one WARN under the execution module. |
| `Small_DroppedDispatches.ALossThatNamesNoNodeLeavesTheNodeOut` | A loss that names no node leaves the first node out of the line. |

## test_run_observer_registry.cpp

The file tests `RunObserverRegistry` on `RecordingObserver` and two fixed gates, one open and one closed. No
test makes a device or a context.

| Test | What it proves |
| --- | --- |
| `Small_RunObserverRegistry.AnEmptyRegistryWantsNoTiming` | A registry with no observer wants no device timing. |
| `Small_RunObserverRegistry.AnUngatedObserverWantsTimingUntilItIsRemoved` | An observer with no gate wants timing until it is removed. |
| `Small_RunObserverRegistry.AnOpenGateWantsTiming` | An observer behind an open gate wants timing. |
| `Small_RunObserverRegistry.AClosedGateWantsNoTiming` | An observer behind a closed gate costs no device timing. |
| `Small_RunObserverRegistry.AnUngatedObserverKeepsTimingOnWhateverAnotherGateSays` | With a closed-gate and an ungated observer added, the registry wants timing. |
| `Small_RunObserverRegistry.ADeliveryReachesAnObserverWhoseGateIsOpenOrAbsent` | A delivery reaches an observer behind an open gate and one with no gate. |
| `Small_RunObserverRegistry.ADeliverySkipsAnObserverWhoseGateIsClosed` | A delivery skips an observer behind a closed gate. |
| `Small_RunObserverRegistry.ARemovedObserverHearsNothingMore` | A removed observer hears no delivery while the others still do. |
| `Small_RunObserverRegistry.RemovingAnUnknownIdLeavesTheObserversAdded` | Removing an id nobody holds removes nothing. |
| `Small_RunObserverRegistry.ClearRemovesEveryObserver` | clear() removes every observer. |

## test_runs_in_flight.cpp

The file tests `RunsInFlight` on one compiled plan and a `RunEnd` whose answer the test sets. No test
makes a device or a context.

| Test | What it proves |
| --- | --- |
| `Small_RunsInFlight.AnAccessToAWrittenBufferMeetsTheNodeThatWritesIt` | The answer holds the plan's label and id and the writing node's name. |
| `Small_RunsInFlight.AnAccessToAReadBufferMeetsNothing` | A region a node only reads is no conflict. |
| `Small_RunsInFlight.ACallSiteIsReturnedOncePerRun` | A file and line is returned once per run, a second line is returned too, and the next run starts afresh. |
| `Small_RunsInFlight.AFinishedRunMeetsNothing` | A submitted run whose `RunEnd` answers true writes nothing more, waited for or not. |
| `Small_RunsInFlight.ASteppedStateIsMetOnlyByARepeatingRun` | The current field of a State the plan steps is met only when the run may take a second step. |
| `Medium_RunsInFlight.ADrivenRunIsMetOnlyFromAnotherThread` | The thread that drives a blocking run is never refused its own buffers. |

## test_run_failures.cpp

How a run picks the failure it returns when a task and a device queue both failed.

| Test | What it proves |
| --- | --- |
| `Small_RunFailures.NeitherFailureSucceeds` | A run with neither failure succeeds. |
| `Small_RunFailures.ATaskFailureAloneIsReturned` | A task failure alone is returned as it is. |
| `Small_RunFailures.AQueueFailureAloneIsReturned` | The queue's failure alone is returned as it is. |
| `Small_RunFailures.TheTaskFailureWinsOverTheQueuesFailure` | With both failures the task failure is the one returned. |
| `Small_RunFailures.LogsTheQueueErrorADroppedTaskErrorHid` | With both failures the queue's message is logged at WARN with the task failure's. |

## test_chain_dag.cpp

The file tests ChainDag, a chained plan's dependencies by position. `ChainDag::of()` is tested on
nodes of a `TaskGraph` whose plan indices the test sets; no test makes a context.

| Test | What it proves |
| --- | --- |
| `Small_ChainDag.ARepeatedEdgeCountsOnce` | An edge given twice is one dependency. |
| `Small_ChainDag.WidthIsTheMostNodesAtOneDepth` | A diamond's width is two, the most nodes at one depth. |
| `Small_ChainDag.OfKeepsOnlySuccessorsLaterInTheOrder` | `of()` keeps a successor later in the order and drops one earlier, which orders two steps. |

## test_lane_plan.cpp

The file tests plan_on_lanes(), the edges a lane assignment keeps.

| Test | What it proves |
| --- | --- |
| `Small_LanePlan.ALaneKeepsEachNodeAfterTheOneBeforeIt` | Each node on a lane keeps one edge, from the node before it. |
| `Small_LanePlan.AnEdgeBetweenLanesIsKeptWhenNothingOrdersIt` | An edge between two lanes that nothing else orders is kept. |
| `Small_LanePlan.AnEdgeKeptEdgesAlreadyOrderIsPruned` | An edge between lanes is pruned when lane order and a kept edge already order its nodes. |
| `Small_LanePlan.RootsAndSinksAreTheEndsOfTheKeptEdges` | A node with two sources and two followers leaves a plan of two roots and of the sinks 3 and 4. |
| `Small_LanePlan.OneLaneHasOneRootAndOneSink` | Three nodes with no dependency on one lane have one root and one sink, since the lane orders them. |

## test_single_lane_planner.cpp

| Test | What it proves |
| --- | --- |
| `Small_SingleLanePlanner.EveryNodeFollowsTheOneBeforeIt` | A diamond on one lane keeps one edge into each node, from the node before it. |

## test_every_edge_planner.cpp

| Test | What it proves |
| --- | --- |
| `Small_EveryEdgePlanner.EveryDependencyIsAnEdge` | Every dependency of a diamond with a redundant edge is kept, and no other edge. |

## test_costed_lane_planner.cpp

The oracle of each test is the schedule worked by hand from the stated costs.

| Test | What it proves |
| --- | --- |
| `Small_CostedLanePlanner.IndependentChainsTakeALaneEachWhenNodesOverlap` | Four independent chains of four 1 us nodes that start 100 ns apart take four lanes, predicted at 4.3 us. |
| `Small_CostedLanePlanner.CostlyEdgesKeepOneLane` | A diamond of 1 us nodes stays on one lane when an edge between lanes costs 100 us. |
| `Small_CostedLanePlanner.ATiedPredictionKeepsFewerLanes` | Two independent 1 us nodes that start 1 us apart take 2 us on one lane and on two, and stay on one. |
| `Small_CostedLanePlanner.EveryDependencyHoldsOnTheChosenLanes` | A diamond with long middle nodes takes two lanes, and every dependency follows from the kept edges. |

## test_fixed_lane_planner.cpp

| Test | What it proves |
| --- | --- |
| `Small_FixedLanePlanner.APlanTakesTheLanesAskedFor` | Four chains asked onto two lanes take two, with two roots, and the plan names its layout `FixedLanes`. |
| `Small_FixedLanePlanner.APlanTakesNoLaneItHasNoNodesFor` | The same chains asked onto 64 lanes take four. |

## test_replay_price.cpp

The oracle of each test is the step worked by hand from the stated costs, on nodes of 1 us.

| Test | What it proves |
| --- | --- |
| `Small_ReplayPrice.AChainTakesItsNodesAndTheGap` | A chain of four nodes takes 4.5 us with a gap of 0.5 us between two steps. |
| `Small_ReplayPrice.ALongLaunchIsTheStep` | The same chain takes 10 us when its launch does. |
| `Small_ReplayPrice.NodesThatOverlapStartAnIssueTimeApart` | Four loose nodes that start 100 ns apart take 1.3 us. |
| `Small_ReplayPrice.EachRootPastTheFirstAddsToTheStep` | Four roots at 5 us each past the first add 15 to a step of 1.5. |
| `Small_ReplayPrice.EachSinkPastTheFirstAddsToTheStep` | Four sinks at 2 us each past the first add 6 to a step of 1.5. |
| `Small_ReplayPrice.OnlyTheDearerEndAddsToTheStep` | Of three further roots at 5 us and three further sinks at 2 only the roots add. |
| `Small_ReplayPrice.ANodeWaitsAnEdgeForASourceAnotherNodeContinues` | A diamond takes 3.3 us with an edge of 300 ns, which its second branch waits. |
| `Small_ReplayPrice.LaneLabelsDoNotChangeThePrice` | The same edges are priced alike whether the plan calls its nodes one lane or four. |
| `Small_ReplayPrice.CostlyRootsTakeAnOpeningKernel` | Four roots at 5 us each take an idle kernel before them and none after, predicted at 2 us. |
| `Small_ReplayPrice.CostlySinksTakeAClosingKernel` | Four sinks at 5 us each take an idle kernel after them and none before, predicted at 2 us. |
| `Small_ReplayPrice.CheapEndsTakeNoKernel` | Roots and sinks of 10 ns take no kernel. |
| `Small_ReplayPrice.AChainTakesNoKernel` | A chain has one root and one sink, and takes no kernel at any cost of an end. |

## test_wave_node_costs.cpp

| Test | What it proves |
| --- | --- |
| `Small_WaveNodeCosts.ANodeCostsOneNodeCostPerStartedWave` | A node costs one node cost per started wave of 1024 work-items, and a node of unknown width one. |

## test_stated_node_costs.cpp

| Test | What it proves |
| --- | --- |
| `Small_StatedNodeCosts.EachNodeCostsWhatWasStatedForIt` | Each node costs the value stated for its position. |

## test_ledger_node_costs.cpp

| Test | What it proves |
| --- | --- |
| `Small_LedgerNodeCosts.ANodeCostsItsMedianRecordedTime` | A node costs the median of its recorded times: 20 ns from 10, 30 and 20. |
| `Small_LedgerNodeCosts.ANodeWithNoRecordCostsTheFallback` | A node with no record costs what the fallback gives. |

## test_lane_race.cpp

`LaneRace` alone: the turns are driven by hand and each timed turn is given a time, so no device
or clock is involved.

| Test | What it proves |
| --- | --- |
| `Small_LaneRace.TheLeaderLeadsThenTheOthersRunOnceInOrder` | A race of three opens with the leader's lead, then one turn of candidate 1 and one of candidate 2, none timed. |
| `Small_LaneRace.ARoundTimesOneBurstOfEachCandidate` | The first and the last round of a race of three each hold every candidate once, and the race takes five rounds. |
| `Small_LaneRace.TheOrderOfTheCandidatesChangesBetweenRounds` | The second round runs the three candidates in another order than the first. |
| `Small_LaneRace.ALongRunIsTimedInFullBursts` | A run of 100 submissions is timed `K_BURST` at a time. |
| `Small_LaneRace.AShortRunIsTimedAsOneBurst` | A run of three submissions is timed as one burst of three. |
| `Small_LaneRace.TheRestOfARunIsUntimedOnTheLeader` | The two submissions a run has left after its last burst run on the leader, untimed. |
| `Small_LaneRace.AShorterRunStartsTheRoundsAgain` | A run of two submissions after a full burst forgets that burst's time and is timed as a burst of two. |
| `Small_LaneRace.ATurnNotMovedPastIsGivenAgain` | A timed turn no `advance()` followed is given again to the next run. |
| `Small_LaneRace.OneFastBurstDoesNotWin` | A candidate at 140 ns once and 250 ns otherwise loses to one at 200 ns. |
| `Small_LaneRace.TheLowestMedianWins` | A candidate at 150 ns three times and 290 ns twice beats one at 200 ns, though its mean is 206 ns. |
| `Small_LaneRace.AMedianIsTheTimeOfOneSubmission` | Bursts of eight submissions of 120 ns and of 100 ns leave medians of 120 and 100. |
| `Small_LaneRace.ATieKeepsTheEarlierCandidate` | Candidates 1 and 2 both at 200 ns leave candidate 1 the winner. |
| `Small_LaneRace.ACandidateFarBehindTwiceLeavesTheRace` | A candidate ten times slower leaves after `K_DROP_ROUNDS` rounds, which decides a race of two. |
| `Small_LaneRace.AWithdrawnCandidateGetsNoTurnAndCannotWin` | A candidate withdrawn before its first turn gets none and does not win. |
| `Small_LaneRace.TheLastCandidateLeftWinsAtOnce` | Withdrawing one of two candidates decides the race for the other. |
| `Small_LaneRace.ARaceOfOneIsDecidedAtOnce` | A race of one candidate is decided before any turn, with no time kept. |

## test_drift_watch.cpp

`DriftWatch` alone, on a winner of 1000 ns a submission; the samples are given by hand.

| Test | What it proves |
| --- | --- |
| `Small_DriftWatch.ASmallChangeIsNoDrift` | Five samples at 1.1 times the winning time are no drift. |
| `Small_DriftWatch.ASlowerWinnerDriftsAtTheLastSample` | Five samples at 1.3 times it are a drift, answered at the fifth. |
| `Small_DriftWatch.AFasterWinnerDriftsToo` | Five samples at 0.7 times it are a drift. |
| `Small_DriftWatch.TwoDisturbedSamplesAreNoDrift` | Two samples of five at 9 times it are no drift, since the median holds. |
| `Small_DriftWatch.AKeptWinnerIsSampledHalfAsOften` | A race that keeps its winner doubles the submissions between two samples. |
| `Small_DriftWatch.ANewWinnerIsSampledAtTheFirstInterval` | A race that changes its winner starts at the first interval again. |
| `Small_DriftWatch.TheIntervalStopsAtItsLongest` | After 64 races that keep the winner, the interval is `K_LONGEST_INTERVAL`. |

## test_raced_steps.cpp

`RacedSteps` over three fake recordings whose every submission moves a `ManualClock` by a fixed
time, 130, 100 and 120 ns. The race waits on a queue of the default device, on which nothing runs.
Unless a row says otherwise each run is one submission, so a timed turn is one submission.

| Test | What it proves |
| --- | --- |
| `Medium_RacedSteps.EverySubmissionAfterTheRaceRunsTheFastestCandidate` | The five submissions after the race of three all run candidate 1. |
| `Medium_RacedSteps.TheLosersAreFreedOnceTheRaceIsDecided` | Once the race is decided, candidates 0 and 2 are freed and candidate 1 is kept. |
| `Medium_RacedSteps.TheLeadRecordsNoOtherCandidate` | The first `K_LEAD` submissions call the recorder for no candidate. |
| `Medium_RacedSteps.ACandidateIsRecordedAtItsFirstTurn` | The submission after the lead calls the recorder once, for candidate 1. |
| `Medium_RacedSteps.ACandidateWhoseRecordingThrowsLeavesTheRace` | A candidate whose recording throws a `sycl::exception` hands its turn to the next one and never runs; candidate 2 wins the race of two. |
| `Medium_RacedSteps.ACandidateWhoseTaskBodyThrowsLeavesTheRace` | A candidate whose recording throws an `int`, as a task body may, leaves the race in the same way. |
| `Medium_RacedSteps.ARaceIsNotCurrentWhenARecordedCandidateIsNot` | A race holding a recorded candidate that is not current is not current. |
| `Medium_RacedSteps.AMidRaceRefreshRefreshesTheStaleRecordings` | Mid-race, the race's refresh refreshes the recording that is not current and leaves the current one alone. |
| `Medium_RacedSteps.AMidRaceRefreshFailsWhenAStaleRecordingOffersNone` | Mid-race, a stale recording with no refresh makes the race's refresh fail with nothing refreshed. |
| `Medium_RacedSteps.ALongRunTimesFullBurstsOfOneCandidate` | In a run of 100 submissions the first timed turn is `K_BURST` submissions of one candidate. |
| `Medium_RacedSteps.ABurstCutByTheEndOfARunIsRunAgain` | A run that ends three submissions into a burst leaves the whole burst to the next run. |
| `Medium_RacedSteps.AWinnerThatSlowsDownIsRacedAgain` | The winner made 1.4 times slower is found by the drift watch, raced again and beaten by candidate 2. |
| `Medium_RacedSteps.ALongerRunRacesTheCandidatesAgain` | A race decided on runs of one submission is run again by the first run of 1000 and not by the second. |
| `Medium_RacedSteps.ADecidedRaceReportsTheWinnersStepTime` | The statistics are candidate 1's with 0.1 us as the measured step. |
| `Medium_RacedSteps.AnUndecidedRaceReportsNoStepTime` | Before a race is decided the statistics are candidate 0's with no measured step. |
| `Medium_RacedSteps.ADecidedRaceRefreshesItsStaleWinner` | Once decided, a refresh renews the winner when it is stale. |
