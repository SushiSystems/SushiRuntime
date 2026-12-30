# api tests: graph/plumbing

The tests of the builder surface, the region composer and the step driver. They are part of `sr_surface_tests`;
[the page of the module's tests](../../README.md) says how to run them. Every test runs on a host runtime
through `TestSupport::HostRuntimeTest` (suites `Small_`), except the ones that need a device or a thread. Those run on the program's runtime through
`TestSupport::RuntimeTest`, and the rows that need a runtime forced onto the scheduler take the program's one through
`TestSupport::LayerRuntimeTest` (suites `Medium_`). Four cases stay `Medium_`: `NdRangeOriginShiftsTheIDTheKernelReceives`, `UntrackedKernelRunsOnTheDeviceOfTheBufferNamed` and
`UntrackedKernelRunsOnTheDeviceNamed` (`Medium_BuilderSurface`; an NdRange and a raw handler have no host form), and
`OffloadedCountIsOfThisRun` (`Medium_RunDriver`; the accepting coordinator completes nodes from its own thread). The two death tests and `Medium_RunDriverLayers` are boundaries.

## test_builder_surface.cpp

The file covers the add() overloads of BuilderSurface that v0.4.0 adds or reorders: launch first,
then access, then callable. `seeded` and `seeded_state` fill a handle with its index plus `K_SEED`,
so a kernel that ran over the wrong elements or received the wrong pointer shows as a wrong word.
`refusal_of` clears a recorder, runs a builder call and returns the message of the refusal the call
left, then clears the recorder again.

### `CountLaunchWithCapturesPassesPointers`

`add(count, In(a), Out(b), kernel)` hands the kernel the two pointers after a `std::size_t` index. Up
to v0.3 the capture form took an Extent only.

### `NdRangeOriginShiftsTheIDTheKernelReceives`

An NdRange rebased with `at(origin)` and a kernel written as `kernel(nd_item, id, pointer)` zeroes
the elements from the origin on and leaves the rest, so the id the kernel receives carries the
origin. The origin and the count of the NdRange are held by `launch/test_nd_range.cpp`.

### `StateRuleOverACountUpdatesAPrefix`

`add(count, state, kernel)` updates the first `count` elements of the State.

### `ALaunchPastItsStateIsRefusedAtAdd`

An Extent whose origin plus size passes the State's size is refused with `InvalidGraph` by add().
The message names the rule, the extent with its origin and the State's size, and the rule is not
recorded.

### Coupled rules

| Test | What it proves |
| --- | --- |
| `AWholeFieldCoupledRuleReadsTheStateItNames` | `add_coupled(Coupled(out, in), kernel)` hands the kernel the current field of the State read after the two fields of the State written. |
| `ALaunchShapedCoupledRuleReadsItsPrefixAndTheSecondState` | `add_coupled(count, Coupled(out, in), kernel)` does the same over the first `count` elements. |
| `ACoupledInputSmallerThanTheOutputIsRefusedAtAdd` | A coupled rule over the whole field whose input State is shorter than its output is refused with `InvalidGraph` by add(). |

### `DynamicTakesItsCapacityBeforeItsAccess`

`add_dynamic(sized(...), capacity, Reads, Writes, kernel)` runs over the live count only.

### Untracked kernels and placement

| Test | What it proves |
| --- | --- |
| `UntrackedKernelRunsOnTheDeviceOfTheBufferNamed` | A buffer on the runtime's last device is written by `add_untracked(n, On(buffer), kernel)`. On a machine with one device that device is 0 and the test proves only that the form records and runs; with two it proves the routing. |
| `UntrackedKernelRunsOnTheDeviceNamed` | The same for a raw kernel placed with `On(DeviceIndex)`. |
| `ALaunchPlacementOnADeviceTheRuntimeLacksStops` | `add_untracked(launch, On(DeviceIndex{device_count}), kernel)` stops the process. The message names the call the user wrote, the index and the device count. |
| `AHandlerPlacementOnADeviceTheRuntimeLacksStops` | The raw form stops the same way. Both tests are in the suite `Medium_BuilderSurfaceDeathTest`, since each starts a child process. |
| `PlacementWatchesTheHandleItNames` | A graph whose `On(buffer)` handle was destroyed before the run is refused with `DanglingResource`. |

### `ExtendRecordsOneNamedRule`

`extend(extension)` calls `extension` once with the Recorder; the two kernels it records are one rule of two nodes.
`AnExtensionsKernelsRunAndTheExtensionIsNotReplayed` adds that the kernels add their results and a run does not call the extension again.

### `ARefusalNamesTheCallTheUserWrote`

One row per family, through the public add(): a State rule past its State, a State rule over a State
that owns no memory, a Coupled rule with a short input and a Coupled launch past its State. Each
message begins with the spelling of the call the user wrote and `rule 0`, and no rule is recorded.

### The kept refusal

| Test | What it proves |
| --- | --- |
| `TheFirstRefusalIsKept` | Three adds are made, the second with a launch past its State. `refusal()` then holds an `InvalidGraph` error whose message begins with `add_rule(launch, state, kernel), rule 1: `, and the graph holds the two valid rules. A later refused `add_rule` over an empty State does not replace it. |
| `ARunReturnsTheRefusalAndRunsNothingUntilCleared` | Two runs in a row return that error and leave the target as it was. After `recorder().clear()` the refusal is gone, and a rule added then runs. |

## test_region_composer/test_region_composer.cpp

The file covers the cross-region ordering the composer makes from the pins of
`region_boundary`, whose own tests are in `tests/engine/region_boundary/`. The plan edges are not
public, so each case records host tasks on a `DynamicGraph` over a buffer of 20 elements, runs one
step and asserts the values the ordering makes right.

### `AnEarlierWriterOrdersAReaderItsPredecessorHalfCovers`

Region 1 holds `w`, which writes elements `[15,20)`. Region 2 holds `p`, which writes `[0,10)`, and
`q`, which reads `[5,20)` and sums it. The sum is 40, which it can be only when `q` ran after `w`.

### `AReaderItsPredecessorCoversStillReadsTheNewestValues`

`p` writes the whole buffer here, and `q` is ordered behind `w` through `p`. The sum is 50.

### `AnEarlierReaderOrdersAWriterBehindAReadingPredecessor`

Region 1 holds `r`, which reads `[0,10)`. Region 2 holds `p`, which reads the same elements, and
`q`, which overwrites them. Both readers see the value the buffer had before `q` ran.

The file covers what a `DynamicGraph` keeps when a commit of its regions throws.

### `AThrowingRegionBuildComposesNothingAndARetryKeepsEveryRegionsValues`

Regions 0, 1 and 2 share one buffer: `a` writes it, `b` and `c` read it. After one run region 1 is
dropped and region 3 is added with a `Testing::RefusingFill`, a host task whose copy throws while
its flag is set and which writes a buffer of its own. The run returns `CompileFailed` and
`compose_count()` has not moved. The flag is then cleared, the next run succeeds and composes once,
and `c` holds what `a` wrote in the second step.

A second mid-commit failure, an allocation that fails after the first region is un-wired, has no
test: the composer offers no seam that makes `std::set::insert` throw.

### `Regression_ARuleChangeDuringACommitComposesOnTheNextRun`

Region 0 holds a `Testing::HookedCopyTask` whose hook sets an empty rule set. The commit of the
first run copies the task after it has read the placement record, so the hook's change lands
inside the commit. The next run composes once more, and the run after it composes nothing. Code
that reads the rules at the start of a commit and the generation at its end tags the old rules with
the new generation and never composes again.

### `AGraphWithTenBuffersSubmitsInTheSameOrderAcross100Runs`

Ten regions each write their own buffer, so every task is an independent root. The graph runs on 100
fresh runtimes with the same seeded executor, and the order the tasks ran in must equal the first
run's. A plan that lists its roots by node address changes that order from run to run (KI-23).

## test_plan_cache/test_plan_cache.cpp

The file tests PlanCache through Graph: a plan is compiled once and again only when it changes.

| Test | What it proves |
| --- | --- |
| `CompilesOnlyWhenTheGraphChanges` | Runs reuse the plan, and a new node compiles it again. That an observer compiles nothing is held for both graph types by `AnObserverRebuildsNothing` in `test_step_driver.cpp`. |
| `AClearedGraphsKeptPlanHoldsNoLabelPointer` | After `Graph::clear()` no node of the kept plan holds a name or origin pointer into the labels the recorder freed; read through `PlanLabelsTestAccess`. |
| `ARuleChangeDuringACompileRecompilesOnTheNextRun` | A `Testing::HookedCopyTask` sets an empty rule set while `PlanCache::build()` copies it, after the build read the placement record. The next run compiles once more and the run after it does not. |
| `Regression_TheCoordinatorSeesTheRulesTheCompileRead` | A rule change made while the compile copies the task does not reach that compile's `prepare()`: the next compile, which reads the newer set, prepares with other rules than the first. |
| `Regression_ADynamicGraphPreparesTheNodesOfEveryRebuiltRegion` | A region rebuilt after a new node is prepared again. |
| `Regression_InstallingOrRemovingACoordinatorRecompiles` | Installing a coordinator, and removing it, each make the next run compile again. |

The three regression tests install the in-memory coordinator of `task` through
`TestSupport::InstalledOffload`, which calls `AdvancedControls::install_offload()` for their own scope and
removes it after, since each test owns its host runtime and the install is undone with the test.

## test_plan_cache/test_copy_plan_replay.cpp

`Medium_StaticCopyPlanReplay` records into a static Graph a node that writes a buffer homed on
device 0 and a node that reads it into a buffer on device 1, so each step needs one planned copy.
It skips on a runtime with fewer than two devices. The first build plans the copies
(coherence_plan_count() is 1). Once the second build has planned the steady state, four more runs
build nothing and call no planner, by compile_count() and coherence_plan_count(). The result of the
first run and of a replayed run both equal a host reference.

`AHostWriteAfterASteadyPlanIsPlannedAgainBeforeTheNextRun` records one node that reads a
`Residency::Planned` buffer into a buffer on device 1. Once the plan is steady, a `write_range()` on
the planned buffer makes the next run call the planner once more, and the result holds the written
values plus one, so the node read the bytes written after the steady plan.

`Regression_ANodeAfterACopyToALowerDeviceWritesItsBufferAtHome` records three nodes over a buffer made
on device 1: one fills it, one reads it into a buffer on device 0, and one adds one to it. The second
puts a copy on device 0, and the sum the third leaves in the buffer shows that it ran on device 1.

## test_plan_cache/test_plan_reuse.cpp

`Small_PlanReuse` holds the reuse of a plan for a recording of equal shape, phase R17 of
`docs/design/LAYERED_EXECUTION/PLAN_REUSE.md`, on a host runtime. Each test records, runs, calls
`recorder().clear()` or `Graph::clear()`, records again and runs.

| Test | What it proves |
| --- | --- |
| `AnEqualRecordingRunsTheNewWorkWithoutACompile` | A launch recorded again with a closure that writes 2 leaves 2 in the buffer; compile_count() stays 1 and reuse_count() becomes 1. |
| `AnEqualHostRecordingRunsTheNewBody` | The same for an `add_host` body. |
| `EachPartOfTheShapeThatDiffersForcesACompile` | One row per part a caller can change: node count, rule name, kind, the handle, offset and length of an access, the reads, and the stamp's name, origin, operation, determinism, placement key, width and parameters. Each row compiles twice, reuses nothing and runs the new work. |
| `AnEqualRecordingAfterGraphClearRunsTheNewWorkWithoutACompile` | `Graph::clear()` keeps the plan: a launch recorded again with a closure that writes 3 leaves 3, with one compile and one reuse. |
| `AnEqualLateBoundRecordingRunsTheNewLateValue` | An `add_dynamic` node recorded again with a live count of 2 and a kernel that writes 2 fills both elements with 2, with no compile. |
| `LateBindingsThatDifferForceACompile` | A late-bound rule followed by a plain launch of the same buffer compiles. |
| `ALateBoundReuseKeepsNothingOfTheOldRecording` | After the reuse, a `weak_ptr` to what the old `sized()` provider captured has expired. |
| `AnEqualStateRecordingRunsTheNewRule` | A State rule recorded again after two steps, adding 100 in place of 1, leaves 202, with no compile. |
| `StateRegionsThatDifferForceACompile` | A rule over another State compiles. |
| `AStateReuseKeepsNothingOfTheOldRecording` | A recording with a State rule and a host body; after the reuse the body's capture has expired. |
| `AnEqualSplitReusesAndASplitThatDiffersInAnyOneFieldCompiles` | Row by row: a launch that declares a split equal to the last reuses the plan, and one whose split differs in one field (axis, extent, reads, writes, operation, parameters, grain, cost, join) compiles. The split carries `K_MAX_SPLIT_PARAMETERS` words, and one row changes word 20 alone. |
| `AReuseUnderACoordinatorPreparesTheNodesAgain` | With an in-memory coordinator installed (`Medium_PlanReuseOffload`), a reuse runs the new body and calls `prepare()` a second time. |
| `AReuseUnderACoordinatorKeepsNothingOfTheOldRecording` | The same, with a `weak_ptr` to the old body's capture expired after the reuse. |
| `APlacementChangeForcesACompile` | `set_placement_rules()` between the two recordings compiles again. |
| `ARestartedGraphIssuesTheIndicesOfTheFirstBuild` | After `Graph::clear()` two rules whose first is renamed, so the plan is built again, take the registration indices of the first build: `TaskGraph::restart()` returned the counter to zero. |

No test covers a node that waits on an explicit `sycl::event`: no recording verb can name one, so
`NodeDescription` has no field for it.

## test_region_composer/test_copy_plan_replay.cpp

`Medium_CopyPlanReplay` records the same two nodes into region 0 of a `DynamicGraph` and skips on a
runtime with fewer than two devices. The first plan is not steady and is planned again at the next
run; once steady, four runs call no planner and compose nothing; a replayed step leaves the bytes of
a freshly planned one. `AHostWriteAfterASteadyPlanIsPlannedAgainBeforeTheNextRun` is the static
test's row for the composer: a `write_range()` after a steady plan rebuilds the region once and the
node reads the written bytes. `ARunAbortedAfterAPlannedCopyLeavesNoBufferHeld` fails a run through a
spliced plan with a host node that throws after the planned copy, and then writes and reads the
planned buffer: the scheduler's abort ran the Leave, so no hold is left.

## test_region_composer/test_graph_partition.cpp

`Medium_GraphPartition` creates a runtime with a profile file in a directory of its own, turns work
sharing on with `WorkSharing::Time`, and skips,
naming what is missing, without a CPU and a second device. A two-region graph over planned buffers
is partitioned as one problem: the report counts both nodes, has a measured step, the bytes equal a
host computation, and after two horizons the profile file holds a throughput line for the nodes'
kind. The cost model has no launch latency, so a measured profile models these small kernels faster
than they run and a horizon would replan and clear the measurement; `slow_compute()` divides each
throughput and keeps the memory bandwidth, so no horizon replans and a fold still reads compute time. The split test also needs a device with memory of its own; it rewrites each capacity so no
pool holds the node whole, installs a `LocalPartKernels` with `AdvancedControls::install_part_kernels()`, and the node then runs as parts, at least two calls of the registered kernel, with the bytes of
the host computation. A region over device-owned buffers runs before anything needs a partition; when a
second region over a planned buffer opens one, both regions are planned for their copies, by
coherence_plan_count(). A dynamic graph and a static graph on one runtime each report their own nodes, each
graph's runs are measured in its report or, when a horizon put a new plan in force, in its journal,
the runtime reports the static graph, which partitioned last, and the profile file's folder
holds one journal per graph, `journals_of()` finding them by name.

## test_region_composer/test_partition_hardware.cpp

Large, on the first machine: a CUDA GPU (the 3080 Ti), a HIP GPU (the integrated GPU) and a CPU in one runtime
made with a profile file and work sharing set to `WorkSharing::Time`. Each test skips, naming what is missing, on a machine without all three. The tests
measure the three graphs of the phase 10 acceptance with the engine's clock, over `world.run(steps)`: the best of seven
timed runs of 32 steps for the independent and the layered graph, the best of three runs of 6 steps for the
chain, after untimed warm-up steps. Every number is printed as `[h9] name value unit` and is meant to be pasted
into `docs/agent/2026_11_02_GLOBAL_HANDLE/REPORT.md`. The three graphs hold a host check of the bytes they leave.
The runtime has no per-device filter, so "the 3080 Ti alone" is the same graph with every buffer stated
`Residency::Device` on the CUDA GPU, which fixes each node there. A forced cut is the chain with the buffers of
its first nodes stated on the CUDA GPU and the rest on the one other device the planned chain used.

| Test | What it proves |
| --- | --- |
| `IndependentEqualNodesWithEveryDeviceStepNoLongerThanOnTheCUDAGPUAlone` | 64 equal nodes: the planned step with every device is at most 1.05 times the step on the CUDA GPU alone, and at most that step when the CPU holds a node. |
| `ALayeredGraphThatFitsWithEveryDeviceStepNoLongerThanOnTheCUDAGPUAlone` | Four layers of 16 nodes that fit on the CUDA GPU: the same two bounds. |
| `AChainLargerThanTheCUDAGPUStepsNoLongerThanItsBestForcedCut` | 24 nodes whose carried buffers hold the CUDA GPU's memory plus a spill of 0.6 times it or half the host memory free when the chain is sized, whichever is less, so the chain is larger than the CUDA GPU and its spill fits the host: the planned step is at most 1.05 times the best of the cuts forced 1, 2 and 4 nodes to either side of the planned cut. A forced cut that does not fit its devices is printed with `fits 0` and left out; at least one must run. |

## test_step_driver/test_step_driver.cpp

The file covers the run entries `StepDriver` gives `Graph` and `DynamicGraph`: that both types
expose the same ones, which `ErrorCode` each kind of failure carries, and what a report counts. The
rows of `Small_RunDriverGraphKinds` run one body on a `Graph` and on a `DynamicGraph`; `record_host`,
`record_add`, `plan_builds` and `on_graph_of` give the body one spelling for both.

### `RunEntries`

`RunEntries<G>` is the list of run entries as `static_assert`s: the eight forms of `run()`,
`run_for()` and `run_until()`, then `run_async()` and `cancel()`, each with its return type, and
`noexcept` where the contract has it.
The template is instantiated for `Graph` and for `DynamicGraph`, so an entry missing from
either, or declared differently, fails the compile.

### `expect_kernel_failed_everywhere`, `AThrowingHostTaskIsKernelFailedFromEveryEntry`

`expect_kernel_failed_everywhere` runs a graph whose host task throws `std::runtime_error` through
`run()`, `run(report)` and `run_async()` with `wait()`, and expects `ErrorCode::KernelFailed` with
the task's text from each. A host task that throws is a failed step, so both rows report
`KernelFailed` from the synchronous and the asynchronous path. The test guards against `CompileFailed` from
`run()` and against the task's own exception leaving `wait()`.

### `AThrowingBuildIsCompileFailed`

No code of the caller runs when the plan is built except the copy of each recorded callable into
its node. The second task is a `Testing::RefusingFill` whose copy throws, so the build throws. It
must yield `CompileFailed` from `run()` and from `run_async()`, which shows that the code
follows the phase and not the exception type.

### `EveryTryEntryRunsOnBothGraphs`

`expect_every_run_entry_runs` calls the eight run entries once each on a graph whose single host
task counts its runs. The count must be twelve on a `Graph` and on a `DynamicGraph`: one, two, one
and two steps from the `run` forms, one each from the two `run_for` forms with a zero
budget, and two each from the two `run_until` forms.

### `ARunWhileAStepIsPendingIsInvalidState`

While a step is pending, `run()` and `run_async()` must return `InvalidState`. That a
second `wait()` on a settled handle is refused is held by `ASecondWaitIsRefusedAsInvalidState` in
`../test_run_handle.cpp`.

### Run observers

| Test | What it proves |
| --- | --- |
| `AddRunObserverReturnsAHandleThatRemovesIt` | `Runtime::add_run_observer()` returns a handle that stands for the observer. A graph run while it is added reaches the observer once, and a run after `reset()` does not. |
| `AnObserverRebuildsNothing` | Two rows, `Graph` and `DynamicGraph`. Adding the first observer, a second, removing one and removing the last must leave the plan built once: device timing is chosen per run, not per plan. Each observer receives every run while it is added. |
| `AnObserverOnADynamicGraphTimesItsNodes` | A `DynamicGraph` with one kernel runs four times: with no observer, after one is added, again with nothing changed, and after it is removed. The plan built before the observer must give records on its first run after the add, and the observer must see no run after the removal. |

### Moving a graph with a pending step

Moving a graph while its step is pending breaks a precondition. A debug build asserts, so the two tests are
not built there. In a release build the move must wait for the step, the handle must then report
`pending()` false and `ready()` true, and its `wait()` must return `InvalidState`
(`MovingAGraphWithAPendingStepEndsTheStep`); the destination must run
(`TheDestinationOfAMoveRunsAfterAPendingStepEnded`). The move returns
as soon as the executor has run the task.

### `OffloadedCountIsOfThisRun`

`TestSupport::AcceptingOffloadCoordinator` is installed through `AdvancedControls::install_offload()` for the
test's scope. It takes every node and completes it unrun from its own thread. A graph of one host task then runs
once, twice and once: the reports count one, two and one dispatches, and the task never runs on the pool. A count
kept since the install would read four in the third report.

### `CountedStep`

`CountedStep` owns a graph of three rules: a `State` increment, a kernel that writes a count into a
`Residency::Host` slot, and a launch sized from that slot with a capacity of eight. A count of nine
makes every step record a device fault, which the driver sees when it checks faults.

| Test | What it proves |
| --- | --- |
| `AFailedRunOfOneStepAdvancesNoState` | A `run()` whose step faults must return an error and leave the `State` on the field it started on, with the starting value five in it. The test guards against a run that advances before it checks, under which the `State` shows six. |
| `AFailedRunOfSeveralStepsNeverAdvancesTheFailedStep` | A `run(3)` whose steps fault must leave the `State` between five and seven. How many steps before the failed one have advanced depends on the layer, which is an inside detail, so the test holds only that the failed step never advanced. |

### `expect_run_for_lasts_until_cancelled`, `ABudgetPastTheClocksRangeRunsUntilCancelled`

`run_for` has no step limit, so the test ends the run from inside: the host task calls `cancel()` on
its own graph at the third step. With a budget of `hours::max()` or `nanoseconds::max()`, the two rows,
the report must say cancelled after exactly three steps. A deadline computed as `now + budget` overflowed for
these budgets and landed in the past, which ended the run after one step. The task throws after a
thousand steps, so a `cancel()` that reached nothing fails the test and does not hang it.

### `ABudgetedRunForStopsWhenTheRuntimesClockPassesTheBudget`

The host task advances the fixture's `ManualClock` by 10 ms per step, and `run_for(35 ms)` must run
four steps, the fourth ending with the clock at 40 ms. The run is not cancelled, so the budget on
the runtime's clock ended it, and no wall time passed into the decision.

### Step hooks

A hook writes the count of finished steps and that count plus 100 into two host words. One kernel
over eight elements reads both and writes the second word into the element the first one names.

| Test | What it proves |
| --- | --- |
| `StepHooksFeedEveryReplayInTheOrderAdded` | Two rows, `Graph` and `DynamicGraph`. After `run(8)` element `i` holds `100 + i`, which needs the hook of step `i` to have run after the kernel of step `i - 1` read its words. A second hook records the word the first one wrote, which fixes the order the two run in. |
| `AStepHookRebuildsNothing` | After `run(8)` and a further `run()` the plan was built once. |
| `ANewRunCountsItsStepsFromZero` | After `run(8)` the hook last saw seven finished steps; a further `run()` shows it seeing zero. |
| `AMovedGraphKeepsItsStepHooks` | A graph with one hook is moved. The destination calls the hook when it runs. |
| `TheSourceOfAMoveHasNoStepHook` | The source records a task of its own, runs, and calls nothing. |
| `AStepHookLargerThanTheInlineStorageRuns` | The hook captures 128 bytes by value, which is more than the 64 a hook is stored in without an allocation, and reads the last of them back when it is called. |

### The error only the asynchronous handler sees

A task submits a `host_task` that throws, which SYCL reports through the asynchronous handler of
the queue and through nothing else. The two tests run in `Medium_RunDriverLayers`, one row on the chain and
one on a runtime forced onto the scheduler. `AnErrorOnlyTheAsynchronousHandlerSeesFailsTheRun` expects
`KernelFailed` from `run()`. `AnAsynchronousErrorDoesNotOutliveTheRun` then expects `Runtime::wait()` to find no error
left in a queue. They are compiled for DPC++ only, since AdaptiveCpp has no `host_task`.

## test_step_driver/test_replay.cpp

Medium. A graph that calls `allow_replay(true)` must leave the bytes layer 1 leaves, and its report must
name the layer that ran. Each workload records a fixed kernel and an `add_dynamic` window whose enabled
flag, count and base change at every step, so a recording that kept one step's window fails the byte
comparison. The layer expected of a replay is `ExecutionLayer::Replay` on CUDA and OpenCL and
`ExecutionLayer::Chain` elsewhere, as decision 4 of `docs/design/GRAPH_REPLAY/README.md` keeps other
backends on layer 1; the tests that need a recording skip on those.

| Test | What it proves |
| --- | --- |
| `AReplayedGraphLeavesTheBytesOfTheChain` | Three runs of 24 steps of a replayed `Graph` and of its twin on the chain leave the same bytes after each run, and each report names its layer. |
| `AReplayedDynamicGraphLeavesTheBytesOfTheChain` | The same for a `DynamicGraph` whose two kernels sit in two regions, under `allow_chain(true)`. |
| `ALongReplayOfChangingWindowsLeavesTheBytesOfTheChain` | 100 steps whose window changes at each, more than a recording keeps copies of its windows in flight, leave the bytes of the chain. |
| `AReplayedWindowPastItsCapacityIsAnInvalidGraph` | A replayed window one element past its capacity fails the run with `InvalidGraph`, not with a device error. |
| `AGraphReplaysOnceItsWindowFitsAgain` | After that failure the same graph replays a window that fits and writes every element. |
| `AGraphNotAllowedToReplayRunsOnTheChain` | A graph that never called `allow_replay()` runs on the chain. |
| `RawGroupsBoundByHandleLeaveTheBytesOfTheChain` | Two independent raw command groups that read their buffer through `bound_operands()` run on the replay layer and leave the chain twin's bytes after each of three runs. |
| `ARecompositionRecordsTheNewPlanOnce` | A raw command group counts its calls: two runs of one composition call it once, the recording's; a region added later recomposes once and records once more. |
| `AFailedRecordingFallsBackToTheChainAndLogsOnce` | A raw command group throws on its first call, which is the recording's. Three runs report the chain, one warning says the recording failed, and every step of every run ran once. |
| `ATimedRunReportsTheChain` | A run while an observer is added reports the chain, as does its observation; the next untimed run replays the recording again, and the bytes match the chain twin. |
| `TheForceChainFlagOfTheConfigKeepsAReplayOnTheChain` | A runtime built with `RuntimeConfig::force_chain` runs an opted-in graph on the chain. |
| `AStateRuleIsRefusedWithItsReason` | A State rule keeps the plan on the chain, and the debug record names the reason once. |
| `ATaskBodyIsRefusedWithItsReason` | A task body that makes no promise keeps the plan on the chain, and the debug record names the reason once. |
| `AReplayOfALaunchAndThreeStepsLeavesTheBytesOfTheChain` | A fixed run of one 16-step launch and three steps more leaves the chain twin's bytes after each of three runs. |
| `ARunOfALaunchAndThreeStepsRecordsTheLaunchOnce` | Two such runs call the command group 17 times, once for the step's recording and 16 for the launch's, and every step ran. |
| `AFailedLaunchRecordingReplaysOneStepALaunchAndLogsOnce` | A command group that throws while the launch is recorded leaves the runs on the replay one step a launch: one warning, no second recording, and every step ran. |
| `AReplayedGraphWithAHookLeavesTheBytesOfTheChain` | A `before_each_step` hook writes a word that a kernel reads, and after each of three runs both buffers of the replay hold the chain twin's bytes. |
| `AWideGraphOnCostedLanesLeavesTheBytesOfTheChain` | Four independent branches of three kernels and a join that reads them all, replayed on the lanes `ReplayLanes::Costed` chooses, leave the chain twin's bytes after each of three runs. |
| `AWideGraphOnOneLaneLeavesTheBytesOfTheChain` | The same under `ReplayLanes::Single`. |
| `AWideGraphWithEveryEdgeLeavesTheBytesOfTheChain` | The same under `ReplayLanes::EveryEdge`. |
| `BodiesThatSubmitFixedWorkLeaveTheBytesOfTheChain` | Two unordered `add_task()` bodies of two kernels each and a third that reads what both wrote, all promising `submits_fixed_work` and `orders_after_dependencies`, replay and leave the chain twin's bytes after each of three runs. |
| `ARecordedBodyFindsTheDeviceOfItsQueue` | A body asks `AdvancedControls::device_of()` for the queue it is handed at each recording, and each answer is device 0. |
| `AWideGraphOnTheLanesAskedForLeavesTheBytesOfTheChain` | Under `replay_lane_count` 2 the report names `RecordedLayout::FixedLanes` and two lanes, and the bytes are the chain twin's. |
| `AVerbatimRecordingReportsThePlansEdges` | Under `ReplayLanes::EveryEdge` the report counts the plan's 12 dependencies, no idle kernel and one step a launch. |
| `ARunOfLaunchesReportsTheStepsOfOne` | A run of a launch and three steps of one kernel reports the steps one launch runs, 16 by default. |
| `ALaunchOfOneNodeRunsOneStep` | Under `replay_launch_nodes` 1 the same run reports one step a launch. |
| `AWideGraphThatIsNotRacedReportsOnlyThePrediction` | With `replay_race` off, 200 steps leave a predicted step time and no measured one. |
| `AWideGraphPastItsRaceReportsTheMeasuredTime` | With the race on, 200 steps leave a measured step time. |
| `AChainedRunReportsNoRecording` | A graph that does not replay reports `RecordedLayout::None`. |
| `AReusedPlanWithChangedCapturesReplaysTheNewWork` | A graph cleared and recorded again before each run, whose two kernels capture a value that changes from run to run, reuses its plan and leaves the chain twin's bytes: the replay runs the new captures, whether it kept, updated or recorded again. |
| `AReusedPlanWithEqualCapturesLeavesTheBytesOfTheChain` | The same graph recorded with the same captures every run leaves the chain twin's bytes. |

## test_step_driver/test_concurrent_replay.cpp

Medium, on the processor alone. Two runtimes of the test each run 40 new graphs of 64 kernels on a
thread of their own, and both threads leave every round's start together. All kernels are of one type
and add the runtime's own step to its own buffer, 1 in one runtime and 1000 in the other, so a kernel
that ran with the other runtime's arguments leaves a wrong sum. Each runtime runs one graph alone
first, which prices its replays. Both tests skip where the processor's backend does not replay.

| Test | What it proves |
| --- | --- |
| `TwoRuntimesThatRecordAtOnceKeepTheirOwnArguments` | Both runtimes allow replay, and every word of both buffers holds its own sum. |
| `ARecordingBesideAnotherRuntimesSubmissionsKeepsItsOwnArguments` | One runtime allows replay and the other does not, with the same result. |

## test_step_driver/test_run_placement.cpp

Small, on a host runtime. A `ScriptedPolicy` answers from a list, one answer per run, and keeps every
`RunDescription` it was shown. The workload is a `DynamicGraph` under `allow_chain(true)` with two
kernels over one seeded buffer in two regions, each stating its width; the second states a cost.
On a host runtime the engine's own run reports `ExecutionLayer::Scheduler`.

| Test | What it proves |
| --- | --- |
| `NoPolicyLeavesTheLayerAndTheBytes` | A graph with no policy, and one whose policy was set and then removed, run on `Scheduler` with the same bytes, and the removed policy is never asked. |
| `ADeviceAnswerTakesTheLayerOfNoPolicy` | A `Device` answer gives the layer and the bytes of the same graph with no policy, and the policy is asked once. |
| `AHostAnswerRunsOnTheHostWithTheEnginesBytes` | Over three runs of five steps, a `Host` answer reports `ExecutionLayer::Host` and leaves the bytes the engine leaves. |
| `EachRunRecordsItsOwnPlacement` | Answers of `Host`, `Device`, `Host` give the layers `Host`, `Scheduler`, `Host`, one question per run. |
| `TheDescriptionCountsWhatThePlanStates` | The description holds 2 nodes, 5 steps, 128 launched items, no unsized node, and the one stated cost of 11 flops and 13 bytes. |
| `AHostAnswerForAPlanOnDeviceMemoryStaysOnTheEngine` | A `Host` answer for a kernel over a `Residency::Device` buffer runs on the engine. |

## test_region_composer/test_cross_vendor_copy.cpp

Large, on the first machine: a CUDA GPU and a HIP GPU in one runtime. Each test skips with its reason when the runtime drives no CUDA GPU or no HIP GPU, so other machines stay green. An AMD card is built in by itself; the GPU of an AMD processor beside an NVIDIA card needs `SR_AMD_ARCH`, such as `SR_AMD_ARCH=gfx1036`, in the environment of `sr build`.

| Test | What it proves |
| --- | --- |
| `ABufferWrittenOnTheCUDADeviceReadsEqualOnTheHIPDevice` | A node on the CUDA GPU writes a 64 MiB buffer of its device memory (the integrated HIP GPU offers no shared USM), a node on the HIP GPU reads it and writes a second buffer, and the second buffer, read through `read_range()`, equals the host reference. An observer installed through `AdvancedControls::install_transfer_observer()` hears every copy; each copy between the two GPUs took `host_staged`, and at least one went from the CUDA GPU to the HIP GPU. The test prints, and does not assert, the time of the run through the pinned staging ring and of a copy through pageable host memory. |

