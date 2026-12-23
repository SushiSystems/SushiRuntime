# scheduler tests

The tests of the `scheduler` module, mirroring `modules/engine/scheduler/`.
`tests/engine/scheduler/CMakeLists.txt` builds them into `sr_scheduler_test_objects`, linked into `sr_engine_tests`. `sr test` runs them
with the rest; `sr run sr_engine_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.
A test's prefix names what it touches: `Small_` touches no device, thread, file or clock, and
`Medium_` touches a device or a thread. The medium tests that need a device take the fixture base of
`tests/support/runtime_environment.hpp`, so the program holds one runtime and one queue.

## compile_event_readiness.cpp, compile_heartbeat_clock.cpp, compile_rebalancer_interfaces.cpp, compile_scheduler_log_category.cpp and compile_worker_pool_settings.cpp

Each file includes one header alone, so the header carries every include it needs. The headers hold
interfaces, the system heartbeat clock (a sleep), a constant and a plain struct, which have no behaviour of their own to test.

## test_dispatch_record.cpp

The file tests the submission rule, the polled events of a dispatch and `submit_dispatch()`, the one
submit sequence a worker and a submit funnel share. The submission rule runs as rows over its inputs;
only the five tests that submit or read a real event need a queue.

| Test | What it proves |
| --- | --- |
| `AnEmptyHostBodySubmittedNothing` | A submission counts as device work when it is a kernel or hands an event over, and not when a host body returns a default event and hands none over. |
| `AnInlineHostNodeIsReady` | A host node that ran inline is pushed ready and holds no event. |
| `ASkippedTaskIsReadyAndNotExecuted` | A skipped or failed task is pushed ready, holds no event and is marked as not executed. |
| `ASubmissionThatReachedNoDeviceIsReady` | A submission that reached no device is pushed ready and holds no event. |
| `ASubmissionThatReachedNoDeviceCarriesItsStepAndDevice` | The same submission still carries its task, step, device index and handed-over events. |
| `AnUnprofiledSubmissionRecordsNoSubmittingThread` | With profiling off no submitting thread is recorded. |
| `AnUnprofiledSubmissionKeepsNoSubmitReading` | With profiling off the polled event keeps no submit reading, since no record is written of it. |
| `AProfiledSubmissionCarriesItsSubmitReading` | Under profiling the polled event carries the steady reading its submit call began at. |
| `ASubmissionThatReachedADeviceWaitsOnItsEvent` | A submission that reached a device is pushed with its event, not ready. |
| `Medium_DispatchRecord.ACompleteProfiledEventStillCountsAsSubmitted` | A host-task event from a profiling queue that completed before the read still counts as submitted. |
| `Small_DispatchRecord.ACompleteEventIsNoWorkWithProfilingOff` | With profiling off a complete event is no device work. |
| `Medium_DispatchRecord.ASubmittedKernelWaitsOnItsEventAndCarriesItsStepAndDevice` | `submit_dispatch()` of a kernel node returns its event, not ready, with the task, step and device it was given. |
| `Medium_DispatchRecord.AHostBodyThatSubmitsNothingIsReady` | `submit_dispatch()` runs a HOST body, and a body that returns a default event is pushed ready. |
| `Medium_DispatchRecord.ATimedDispatchCarriesASubmitReading` | A timed `submit_dispatch()` carries the steady reading taken before its submit call. |
| `Medium_DispatchRecord.ACheckedHostBodyThatFailsReturnsItsError` | A host body that returns an error leaves `submit_dispatch()` with that error and no exception. |
| `Medium_DispatchRecord.AThrowingCommandGroupLeavesWithItsException` | A command group that throws leaves `submit_dispatch()` with its exception, which the caller names. |

The fixture derives its profiling queue from the context and device of the program's queue, once per
process, because the program's queue does not profile.

## test_event_polling.cpp

`ActiveEventList` must never drop an in-flight event. A dropped event leaves the successors of a
task untriggered and deadlocks the run. The list checks pin the inline-then-spill contract on the
data structure, without a live scheduler: they push far past the inline capacity, remove in every
order, and assert that nothing is lost and that swap-with-last identity holds across the boundary
between inline and spilled storage. A task is a tag in the pointer slot; the list never reads it.

| Test | What it proves |
| --- | --- |
| `PushNeverDropsBeyondInlineCapacity` | The list keeps every pushed event, in push order, across inline and spill storage. |
| `RemoveAtDrainsEveryEventExactlyOnce` | Removing index 0 until empty yields each pushed event once. The tail moves to the front on every step, which crosses the inline and spill boundary repeatedly. |
| `RemoveAcrossInlineSpillBoundary` | Removing an inline slot moves the one spilled tail entry into the freed slot. |
| `RemoveAtOutOfRangeIsANoOp` | `remove_at` past the end changes nothing. |
| `RemovingTheLastEntryMovesNothing` | Removing the last entry leaves the others where they were. |
| `TheFirstFailureStays` | `keep_first_failure` keeps the first failure whatever follows. |
| `TheFirstFailureIsLoggedNowhere` | The first failure is kept without a line. |
| `ALaterFailureIsLoggedAtWarnUnderTheSchedulerModule` | A later failure is logged once, at Warn, under the `scheduler` module. |
| `ALaterFailureLineNamesBothFailures` | The line names the dropped failure and the kept one. |
| `EveryLaterFailureIsLogged` | Three failures give two lines. |
| `AnEventThatCompletesIsNotAStallDrive` | A poll that finds progress counts no stall drive. |
| `AReapedTaskReleasesItsSuccessors` | A reaped task puts the successors it freed on the queue it was polled with. |
| `AReapedTaskRetiresItsOwnUnitOfTheLatch` | A reaped task counts its successor before it retires its own unit, so the latch drains only after the successor retires. |
| `CountsAStallDrive` | Over an `InMemoryEventReadiness` that never completes on its own, the stall waits on the oldest event once and counts one stall drive. |
| `ACompleteEventIsReapedWithoutAStall` | An event the port reports complete is reaped on the first poll, flushed once, with no stall drive. |

The polls take a real `Deque`, the queue type the scheduler passes. The log lines go through
`LogCapture`, which installs a process-wide sink; an injected sink would let them run with no shared state.

## test_in_memory_event_readiness.cpp and test_sycl_event_readiness.cpp

`EventReadinessContract` (`tests/support/event_readiness_contract.hpp`) runs small on
`InMemoryEventReadiness` over a default event and medium on `SYCLEventReadiness` over an empty
host task of the program's queue: an event the adapter waited on is complete. Two small cases
beside it check that the in-memory event is pending until `complete()` and that every wait counts.

## test_failure_naming.cpp

| Test | What it proves |
| --- | --- |
| `ATaskIsDescribedByItsName` | `describe_task` names a task by its name; the task is a `RangeTask`. |
| `ANodeIsDescribedByNameAndIndex` | A node is described by its name and its registration index. |
| `AFailureKeepsItsCodeAndNamesTheTask` | A named failure keeps the code and puts the task before the cause. |

## test_in_memory_telemetry.cpp

| Test | What it proves |
| --- | --- |
| `CountsOneWorkerPerQueueDepth` | In-memory telemetry counts one worker per held queue depth. |
| `AnswersEachWorkerWithItsHeldValues` | In-memory telemetry answers each worker with the depth and total held for it. |

## test_offload_gate.cpp

The file tests `OffloadGate` against `InMemoryOffloadCoordinator`, the adapter beside the port, and a real
`PlacementRules`.

| Test | What it proves |
| --- | --- |
| `AnOffloadableNodeIsOfferedToTheCoordinator` | An offloadable node is offered to the installed coordinator. |
| `AnAcceptedOfferIsCounted` | An offer the coordinator accepts is taken and counted. |
| `ARefusedOfferIsNotCounted` | An offer the coordinator refuses is not counted. |
| `TheGateOffersNothingWithNoCoordinator` | With no coordinator installed nothing is offered. |
| `TheGateOffersNothingThatIsNoNode` | A task that is no graph node is never offered. |
| `TheGateOffersNothingThatIsNotOffloadable` | A node that is not offloadable is never offered. |
| `TheGateOffersNothingToAnAbortingRun` | Nothing is offered while the run is aborting. |
| `Regression_ANodeAnAbortingRunSkipsForgetsItsAttempts` | A node with two dispatches counted that an aborting run skips has none counted afterwards. |
| `PrepareReachesTheCoordinatorWithTheRulesItWasGiven` | `prepare` reaches an installed coordinator with the rules it was given. |


## test_part_ledger.cpp

`TakeReturnsTheRecordsInOrderAndKeepsNone`: two records come back from `take()` in the order they were
kept, and a second `take()` returns none.
## test_quiescence_latch.cpp

| Test | What it proves |
| --- | --- |
| `AnEmptyLatchDoesNotWait` | An empty latch's wait returns at once. |
| `Medium_QuiescenceLatch.TheWaiterWakesAfterTheLastRetire` | A waiter wakes only after the last of three units retires. |
| `TheDrainCallIsMadeByTheRetireThatEndsTheRun` | Of two retires of a closed latch, only the one that empties it makes the drain call. |
| `Regression_ALatchThatEmptiesDuringTheRunMakesNoDrainCall` | A latch that empties before `close()`, as when every node left is out at a worker, makes no drain call. |
| `AnEndedRunLeavesTheLatchEmptyAndOpen` | After a run has ended, `wait()` returns at once and an emptied latch makes no call until it is closed again. |
| `Medium_QuiescenceLatch.Regression_TheEndOfARunMakesNoCallOfTheNextRun` | In 500 runs that end on another thread, a call named once `wait()` has returned is never made by the run before. The interleaving is up to the machine, so a pass is no proof; the thread sanitizer sees the unordered read in any interleaving. |

## test_range_task.cpp

The file covers `RangeTask`, the primitive for divisible workloads: the grain threshold, that
`split()` yields a distinct sub-task while work remains, that repeated splitting shrinks the owner
and terminates, that `split()` returns `nullopt` below the grain, and that the constructor refuses a
reversed range. All tests are deterministic.

| Test | What it proves |
| --- | --- |
| `Small_RangeTaskThreshold.IsSplittableAgreesWithSplitAroundTheThreshold` | Rows of (offset, size): a range splits only when the half it keeps reaches the grain of 1024, so the first size that splits is 2047, from offset 0 and from 4096; `is_splittable()` and `split()` agree on every row. |
| `SplitHandsOffDistinctChunksUntilExhausted` | Repeated splitting hands off a distinct chunk each time until the owner is below the grain. The helper keeps every chunk alive, so a freed and reused address cannot pass for a duplicate. |
| `AnExhaustedOwnerHandsOffNothing` | Once below the grain, `split()` reports nothing to hand off. |
| `AnEmptyRangeIsAcceptedAndDoesNotSplit` | An empty range is accepted and does not split. |
| `Small_RangeTask.SplitPartsCoverTheRangeExactlyOnce` | The ranges the parts of [37, 10044) hold, read through `range()`, cover it once, with no gap and no overlap. |
| `Medium_RangeTaskDeathTest.AReversedRangeStopsAtConstruction` | `RangeTask(8, 4, ...)` stops the process. A death test starts a child process. |

`range()` is the range `execute()` hands the kernel, so the coverage check needs no handler.

## test_run_outcome.cpp

| Test | What it proves |
| --- | --- |
| `TheFirstFailureWins` | The first recorded failure is kept and a later one is not. |
| `AFailureAbortsTheRun` | A recorded failure aborts the run. |
| `ClearingTheFailureResetsTheFailureAndTheAbort` | `clear_failure` resets the failure and the abort it caused. |
| `CancellationAbortsWithoutAFailure` | `cancel` aborts the run and records no failure. |
| `ClearingTheCancellationLiftsTheAbort` | `clear_cancellation` lifts the abort. |
| `TheCancelSignalFollowsACancelAndItsClearing` | The signal `cancel_signal()` returns turns on at `cancel` and off at `clear_cancellation`. |

## test_recording_task_migrator.cpp

| Test | What it proves |
| --- | --- |
| `KeepsEveryRequestInOrder` | The recording migrator keeps every request in arrival order. |

## test_recording_rebalance_strategy.cpp

| Test | What it proves |
| --- | --- |
| `CountsEvaluationsAndMigratesNothing` | The recording strategy counts its evaluations and asks for no migration. |

## test_dispatch_placement.cpp

`place_for_dispatch()` (`dispatch_placement.hpp`) places a graph node at its first dispatch, over a
`USMAllocator` on host memory of two devices; nothing builds a queue.

| Test | What it proves |
| --- | --- |
| `CachesTheDefaultDeviceOfARegionlessNode` | A node with no region and nothing stated is cached on device 0 and marked placed. |
| `CachesTheOwnerOfTheNodesRegion` | The device the placement rule picks, the owner of the written region, is the one cached. |
| `Regression_ACopyOnALowerDeviceDoesNotMoveTheNode` | A node whose written buffer was made on device 1 stays on device 1 when a coherence plan has put a copy of the buffer on device 0. |
| `APlacedNodeKeepsItsDeviceOnALaterDispatch` | A placed node is not placed again: after its region's owner changes, a second call keeps the first device. |
| `RefusesAPlacementPastTheDeviceCount` | `place_on(2)` with two devices is refused with `InvalidGraph`, naming the index and the count, and nothing is cached. |
| `PlacesARebindableNodeWhoseRegionsSpanTwoDevicesOnItsAnchor` | A rebindable node that writes on device 0 and reads on device 1 is placed on device 0, the owner of its written region, and marked placed; a fixed node over the two contexts is refused, as `tests/engine/task` checks. |

## test_task_scheduler.cpp

The file builds each scheduler from a topology view over `InMemoryTopologyProvider` and
`MatrixDistanceModel`, a device set and an allocator, the parts a `RuntimeContext` would supply,
because a module test names no execution header. The device set of `Hardware` builds its queues
through an `InMemoryQueueFactory` and its allocator takes host memory, so no fixture touches an
accelerator.

### Small_NodePlacement and Medium_NodePlacement

The pool has two floating workers over a device set of two host entries on NUMA node 0, and its
rounds run on a `SeededExecutor` the fixture drains after each submission. The device set builds
no queue until one is asked for. Each node is a host node that submits device work, so the
scheduler places it and then asks the set for a queue; its work records the queue it receives.
The placement rules themselves are `Small_DispatchPlacement` in `test_dispatch_placement.cpp` and
`Small_NodePlacementRule` in the task tests.

| Test | What it proves |
| --- | --- |
| `Small_NodePlacement.APlacementPastTheDeviceSetFailsTheRun` | `place_on(2)` on a two-entry set fails the run with `ErrorCode::InvalidGraph`, naming the node, the index and the device count; the node's work does not run, and no queue is built. |
| `Medium_NodePlacement.APlacedNodeIsHandedTheQueueOfItsDevice` | The queue-building path: a node placed with `place_on(1)` receives entry 1's queue. The in-memory factory builds each entry its own host queue, and the test first asserts that the two entries' queues differ. |

### Small_OffloadSeam

The file pins what the scheduler tells an offload coordinator. A coordinator bumps the version of
every buffer a reported node writes and may send an offered node to another machine, so a node of
an aborted run must reach neither call. Each aborted-run test first runs one node on a healthy run and
asserts the count it expects to stay fixed, so a coordinator that was never called cannot pass.
The coordinator is `InMemoryOffloadCoordinator`, which declines every offer until told to accept.
The pool has two floating workers over a host context, and its rounds run as jobs of a
`SeededExecutor` that the test settles before it waits, so no thread starts. The nodes are native
host nodes, so no test submits to a queue.

| Test | What it proves |
| --- | --- |
| `AHealthyRunOffersAnOffloadableNode` | A healthy run offers an offloadable node once. |
| `ACancelledRunOffersNoNode` | After `request_cancellation()` the offer count stays at one and the node does not run. |
| `AFailedRunOffersNoNode` | After a node whose work threw, the offer count stays at one and the node does not run. |
| `ANodeSkippedByACancelledRunIsNotReportedAsCompleted` | A node of a cancelled run does not reach `on_local_completion()`. |
| `ADisabledNodeIsNotReportedAsCompleted` | A late-bound node disabled for the step does not reach it. |
| `ANodeWhoseWorkThrewIsNotReportedAsCompleted` | A node whose work threw does not reach it. |
| `ADeclinedOfferIsNotCounted` | `offloaded_task_count()` stays at zero for a declined offer, and the node runs on the pool. |
| `AnAcceptedOfferIsCounted` | An accepted offer raises the count to one and the pool does not run the node. |
| `ACompletedRemoteNodeStaysCounted` | `complete_remote()` drops the reference the coordinator held and leaves the count at one. |
| `AFailedPartEndsItsNodeAndTheRun` | `fail_part()` on the last share fails the run with the error it was given, reports the node as completed, skips its successor and drops the reference the runner held. |
| `AFailedPartLeavesTheNodeToItsOtherShares` | With another share out, the run fails and the node is not reported yet. |
| `Regression_ARunDoesNotEndWhileANodeIsOut` | With its only node out at a worker the run makes no drain call; it makes one after `complete_remote()` has released the node that closes the run. |

The poller calls `on_local_completion()` before it drops the in-flight count, so the recorded list is final when `wait_quiescent()` returns.

### Medium_PausedPool

The pool is one floating worker on a thread, whose pause is a `ManualIdlePause`: no time ends it.
Each test starts once the worker has entered it, so a worker that goes on was woken.

| Test | What it proves |
| --- | --- |
| `Regression_TheEndOfARemoteNodeWaitsForNoPause` | `complete_remote()` wakes the worker, which runs the node's successor. |
| `ABatchOfRootsEndsNoPause` | `submit_batch()` wakes no worker; `stop()` then runs the root. |
| `StoppingThePoolEndsThePause` | `stop()` returns while its worker is in a pause. |

### Execution and stop

The `Small_` cases build the scheduler over a host context and call `set_executor()` with a
`SeededExecutor`, so each worker round runs on the test's thread when the test settles the
executor, and `stop()` runs the rounds left. `ExecutesExactlySubmitted` is the one case on real
worker threads: it checks the thread shell around the same rounds. Heavy load is tested by
`tests/engine/execution/benchmark_scheduler_execution_engine.cpp`.

| Test | What it proves |
| --- | --- |
| `Medium_SchedulerIntegration.ExecutesExactlySubmitted` | The scheduler runs exactly the 2000 tasks submitted; the test waits on `wait_quiescent()`. |
| `Small_TaskScheduler.ALateHighPriorityNodeRunsFirstOnOneWorker` | A priority node submitted after fifty others runs first. The pool has one worker and the nodes are queued before `start()`, so the order is the scheduler's alone. |
| `Small_TaskScheduler.ALateHighPriorityNodeRunsFirstOnFourWorkers` | The same with four workers: the first round to run takes the priority node before its own deque or a steal, so it runs first whichever worker that is. Submitting before `arm_for_execution()` on a started pool promises no order, because the workers drain at once, so no test does it. |
| `Small_TaskScheduler.AbruptStopDrains` | `stop()` right after `submit`, before any round ran, drains every one of the 1000 submitted nodes. |
| `Medium_TaskScheduler.AWorkerCountOfZeroAsksForOneWorkerPerLogicalCore` | A worker count of 0 gives the platform's `hardware_concurrency` count, up to the pool maximum. |

### Medium_TaskSchedulerFunnel

Each row builds a pool of two floating workers on threads over one `Hardware` entry, without
(`false`) and with (`true`) `WorkerPoolSettings::submit_funnel`, and starts and arms it. The funnel
is a thread of its own whichever shell runs the rounds, so the rows are medium. The nodes are
kernel nodes whose command group is a host task on the entry's host queue, so a node reaches a
queue and counts its run without device code. Each row expects the same runs; only the funnelled
count follows the row.

| Test | What it proves |
| --- | --- |
| `AKernelNodeRunsOnceAndIsCountedOnlyWhenFunnelled` | A kernel node runs once, and `funnelled_task_count()` is 1 with the funnel and 0 without. |
| `ACancelledRunSubmitsNoKernelNode` | After `request_cancellation()` the node does not run and nothing is funnelled. |
| `ADisabledKernelNodeIsSubmittedNowhere` | A late-bound node disabled for the step does not run and nothing is funnelled. |
| `ACheckedHostBodyThatFailsFailsTheRunWithItsCode` | A host body that returns `AllocationFailed` fails the run with that code and the node's name, on the worker or on the funnel thread. |
| `AThrowingSubmissionFailsTheRunNamingTheNode` | A command group that throws fails the run with an error naming the node, on the worker or on the funnel thread. |
| `AKernelNodeAfterAFailedSubmissionIsSkipped` | After that failure, a later kernel node of the run does not run and is not funnelled. |
| `ANodeMarkedToRunOnAbortRunsAfterAFailureAndAnUnmarkedOneIsSkipped` | After a failure, a host node marked `runs_on_abort` still runs and an unmarked one is skipped. |
| `StopEndsAPoolWhoseFunnelIsIdle` | `stop()` after `disarm()` ends the pool with its funnel idle, and the run and the count stand. |
| `StopRightAfterSubmitRunsEveryKernelNode` | `stop()` right after 200 submissions runs every node, all through the funnel when it is on. |
| `DeviceSubmittingHostNodesSubmitOnlyFromTheFunnelThread` | Sixteen HOST nodes whose body submits a host task on its queue and sixteen kernel nodes all run; with the funnel on all 32 are funnelled and every body and command group runs on one thread that is not the test's (`support/submitting_threads.hpp`). |
| `AFloodPastTheRecordRingSubmitsOnlyFromTheFunnelThread` | 4096 kernel nodes, four times the record ring, all run; with the funnel on all are funnelled and every command group runs on one thread, so a full ring sent none to a worker. |

### Steal order

NUMA-aware hierarchical work stealing is checked on any hardware through a synthetic topology. An
`InMemoryTopologyProvider` gives core i the node i % 2, with a matching `MatrixDistanceModel`. The
schedulers are built and not started, with an empty device set.

| Test | What it proves |
| --- | --- |
| `Small_NumaStealTest.LocalVictimsPrecedeRemote` | With the pool pinned to cores on two nodes, every worker lists its same-node victims before any remote one. A machine with one core has no victim to order. |
| `Small_NumaStealTest.FlatTopologyKeepsAllVictims` | A flat topology gives each of four workers every other worker as a victim, once. |

### Pool lines

The scheduler is built over an empty device set, with no thread started. The lines go through
`LogCapture`, which installs a process-wide sink.

| Test | What it proves |
| --- | --- |
| `Small_TaskScheduler.ARequestPastTheLargestPoolIsCutToIt` | A request past the largest pool is cut to it. |
| `Small_TaskScheduler.ACutRequestIsLoggedAtWarnNamingBothCounts` | The cut is logged once, at Warn, naming the requested count and the maximum. |
| `Small_TaskScheduler.AWorkerCountInsideTheLimitsLogsNoWarning` | A request inside the limits logs no warning. |
| `Small_TaskScheduler.APinnedWorkerWhoseCoreHasNoNumaNodeIsLogged` | A pinned worker whose core the topology does not list is mapped to NUMA node 0 and a Debug line says so, one per worker the pool kept. |
| `Small_TaskScheduler.AFloatingPoolLogsNoCoreMapLine` | A floating pool logs no such line; the test first asserts the sink saw the constructor's own line. |
| `Small_TaskSchedulerCancel.LogsTheTasksASkippedRunLeftUnrun` | A cancelled run logs exactly one INFO naming the five tasks it skipped. |
| `Small_TaskSchedulerCancel.TheCancelSignalFollowsARequestAndAReset` | The signal `cancel_signal()` returns turns on at `request_cancellation()` and off at `reset_cancellation()`. |
| `Small_TaskSchedulerCancel.ARunNobodyCancelledLogsNoSkipLine` | A run nobody cancelled logs no skip line; the test first asserts the sink saw the pool's own line. |

## test_submit_release.cpp

Small, on nodes built by hand with no queue. `placed_kernel` builds a kernel node placed on a device and
`placed_task` a host node that submits device work, with or without the promise of
`NodeOptions::orders_after_dependencies`.

| Test | What it proves |
| --- | --- |
| `Small_SubmitRelease.TwoKernelsOnOneDeviceAreAdmitted` | `may_release_at_submit()` admits two whole kernel nodes on one device. |
| `Small_SubmitRelease.APromisedTaskIsAdmittedOnEitherSide` | A promised task is admitted after a promised task, after a kernel and before a kernel. |
| `Small_SubmitRelease.ATaskWithoutThePromiseOrWithoutDeviceWorkIsRefused` | A task without the promise is refused on either side, and so is a promised host node that submits no device work. |
| `Small_SubmitRelease.EachRefusedPairWaitsForCompletion` | Eight pairs are refused: a host successor or predecessor without the promise, the sentinel, another device, an unplaced, an offloadable or a cut successor, a cut predecessor. |
| `Small_SubmitRelease.ASubmitPushesTheSuccessorItWasTheLastPredecessorOf` | `release_successors_at_submit()` pushes a successor with one outstanding predecessor and returns 1. |
| `Small_SubmitRelease.AReleasedSuccessorHoldsOneUnitOfTheLatch` | A released successor adds one unit to the quiescence latch. |
| `Small_SubmitRelease.ASuccessorWithAnotherOutstandingPredecessorIsLeft` | A successor with two outstanding predecessors is not pushed. |
| `Small_SubmitRelease.AWorkerAtTheInFlightBoundReleasesNothing` | With `K_SUBMIT_RELEASE_IN_FLIGHT` events in flight nothing is released. |
| `Small_SubmitRelease.TheReapDoesNotPushAReleasedSuccessorAgain` | The completion of the submitted node does not report the released successor a second time. |

## test_steal_order.cpp and test_worker_pool_sizing.cpp

Small, on values alone. `build_steal_order()` over an in-memory topology of four cores on two nodes:
a pinned worker takes its core's node, an unlisted core sits on node 0, node-local victims come first
and count as the local tier, a floating pool is all local, and one machine always gets one order.
`size_worker_pool()`: 0 workers runs one per core, a machine of no cores counts as one, the count is
capped, a pinned range that starts past the last core starts at core 0, one wider than the machine
keeps the cores from its start to the last, and a floating pool is not clamped.

## test_thermal_proxy_strategy.cpp

The file drives the real `ThermalProxyStrategy` with `InMemoryTelemetry` and `RecordingTaskMigrator`.
The strategy migrates work away from a throttled worker, whose queue backs up while its completion
crawls, toward the least-loaded one, and leaves alone a long queue that still drains fast.
`completed_task_count()` is cumulative, so the strategy reads the change since its previous evaluation.

| Test | What it proves |
| --- | --- |
| `RescuesThrottledWorker` | A worker with a deep queue that completes at most 5 tasks is migrated half the gap to the shortest queue. |
| `IgnoresFastWorkerWithLongQueue` | A deep queue that drains faster than 5 tasks is not migrated. |
| `NoMigrationWhenBalanced` | Balanced or shallow queues trigger no migration. |
| `SingleWorkerIsNoOp` | A single worker triggers no migration. |
| `AMigrationMovesAtLeastTenTasks` | Queues of 25 and 20 move 10 tasks, not half the gap of 2. |
| `TheCompletionRateIsTheChangeSinceThePreviousEvaluation` | The same completed totals look fast at the first evaluation and throttled at the second. |

## test_manual_heartbeat_clock.cpp

The file tests `ManualHeartbeatClock`, which the coordinator tests step. Each test pauses a thread on the
clock and waits for its pause with `wait_for_pauses()`.

| Test | Promise |
| --- | --- |
| `Medium_ManualHeartbeatClock.AdvancingByOneBeatEndsOnePause` | `advance(1)` ends one pause, and the pause is counted. |
| `Medium_ManualHeartbeatClock.ReleaseAllEndsAPauseNoBeatWasGrantedTo` | `release_all()` ends a pause that no beat was granted to. |

## test_timed_idle_pause.cpp and test_manual_idle_pause.cpp

`IdlePauseContract` (`tests/support/idle_pause_contract.hpp`) runs on both adapters, the timed one with
a pause of an hour: a worker with work does not pause, a wake ends the pause of a worker that was just
told of no work, and `wake_all()` ends two pauses.

| Test | Promise |
| --- | --- |
| `Medium_TimedIdlePause.APauseNobodyEndsIsOverAfterItsTime` | A pause of 1 ms ends with no wake. |
| `Medium_ManualIdlePause.WaitForPausesReturnsDuringThePause` | `wait_for_pauses(1)` returns while the worker is in the pause. |
| `Small_ManualIdlePause.CountsEveryWake` | Both wakes are counted, though no worker pauses. |

## test_workload_coordinator.cpp

The file covers `WorkloadCoordinator` on `InMemoryTelemetry`, `RecordingTaskMigrator` and
`RecordingRebalanceStrategy`. The four beat tests call `beat()`, the evaluation one heartbeat makes,
on the test's own thread; the drives are tested in their own files.

| Test | Promise |
| --- | --- |
| `OneBeatEvaluatesTheStrategyOnce` | One beat evaluates the active strategy once. |
| `AMigrationTheStrategyRequestsReachesTheMigrator` | A migration the strategy asks for during a beat reaches the migrator. |
| `SetStrategyHandsTheNextBeatToTheNewStrategy` | After `set_strategy()` the next beat evaluates the new strategy and not the old one. |
| `ABeatWithNoStrategyMigratesNothing` | A beat with no strategy set migrates nothing. |
| `StartBeatsTheStrategyThroughItsDrive` | `start()` hands the drive the beat: the first job of an `ExecutorHeartbeatDrive` evaluates the strategy once. |

## test_executor_heartbeat_drive.cpp

`Small_ExecutorHeartbeatDrive` runs the drive on a `SeededExecutor` and a `ManualClock` and counts
the beats it makes.

| Test | Promise |
| --- | --- |
| `BeatsOnceForEachIntervalTheClockMoves` | The job beats on its first run, and again only once the clock moves one interval on. |
| `NoBeatFollowsStop` | A job that runs after `stop()` neither beats nor posts itself again. |
| `ASecondStartLeavesOneJob` | Two `start()` calls, or a restart before the job ran, leave one job posted. |

## test_thread_heartbeat_drive.cpp

`Medium_ThreadHeartbeatDrive` starts the drive's thread and steps it with a `ManualHeartbeatClock`, so
no test sleeps, polls or loops: `advance()` ends one pause and `wait_for_pauses()` returns when the
thread has entered the pause that follows its beat.

| Test | Promise |
| --- | --- |
| `BeatsOnceForEachBeatTheClockGrants` | The started thread beats once, then once more for each beat the clock grants. |
| `NoBeatFollowsStop` | After `stop()` returns, advancing the clock makes no beat. |
| `ASecondStartLeavesOneThread` | Two `start()` calls leave one thread, which beats once per granted beat. |
