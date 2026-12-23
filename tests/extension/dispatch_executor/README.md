# dispatch_executor tests

The tests of the `dispatch_executor` module, mirroring `modules/extension/dispatch_executor/`.
`tests/extension/dispatch_executor/CMakeLists.txt` builds them into `sr_dispatch_executor_test_objects`, linked into
`sr_extension_tests`. `sr test` runs them with the rest; `sr run sr_extension_tests --
--gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.
The executor runs small on a host runtime in `test_dispatch_executor.cpp`, the cache in
`test_worker_buffer_cache.cpp`. The threads, the pull over a connection and the real device
contexts are the boundary checks of `Medium_DispatchExecutorTest` in
`tests/extension/distributed/test_worker_agent/test_worker_agent.cpp`.

`TestSupport::FakeInstanceMemory` makes the memory of the cache and copies its bytes. The address it
gives for device memory is a decoy of zeros, so a test sees a host access that went past the port.

## compile_*.cpp

Each `compile_<header>.cpp` compiles one header of the module on its own, so the header carries every
include it needs: `dispatch_executor`, `dispatch_executor_log_category`, `dispatch_job`, `dispatch_run`,
`dispatch_recorder`, `dispatch_settler`, `held_tasks` and `worker_buffer_cache`. The runtime promises of
these bricks are held by `test_dispatch_executor.cpp` and `test_worker_buffer_cache.cpp`.

## test_cache_budget.cpp

| Test | What it proves |
| --- | --- |
| `WithNoRequestEachDeviceGivesHalfItsMemory` | Two devices give half of their memory each, and the total is the sum. |
| `ADeviceThatReportsNoSizeGivesTheFixedAmount` | A device of unknown size gives `K_UNSIZED_DEVICE_CACHE_BYTES`. |
| `ARequestIsTheTotalAndEveryDeviceMayHoldAllOfIt` | A request is the total and the limit of each device. |
| `HostMemoryGivesAtMostHalfOfItself`, `AHostOfUnknownSizeMayHoldTheTotal` | Host memory is capped at half of the machine's, or at the total when its size is unknown. |
| `ASpaceAnswersItsOwnShare` | `in_space()` gives the limit of the host, of a device, and 0 for a device that is not there. |

## test_cache_lease.cpp

| Test | What it proves |
| --- | --- |
| `AnEmptyLeaseNamesNoMemory` | An empty lease has a null view and converts to false. |
| `AMovedLeaseCarriesThePin`, `AssigningALeaseGivesTheOldPinBack` | A move carries the pin, and an assignment gives back the one it replaces. |
| `ReadBringsBackTheBytesADeviceHolds`, `AReadThatFailsReturnsWhy` | `read()` copies through the device and passes its error on. |
| `ACommitAfterTheCacheWasClearedKeepsNothing` | A commit on memory the cache let go of serves no later input. |

## test_worker_buffer_cache.cpp

`Small_WorkerBufferCache` builds the cache with a budget of three 100-byte buffers.

### Memory

| Test | What it proves |
| --- | --- |
| `ReleaseFreesAnUnpinnedBuffer`, `ReleaseOfAPinnedBufferFreesItWhenTheLastLeaseGoes`, `ReleaseLetsEveryCopyOfABufferGo` | `BUFFER_RELEASE` frees a buffer in every space, pinned memory with its last lease. |
| `BudgetEvictsTheLeastRecentlyUsedUnpinnedBuffer`, `PinnedBuffersAreNotEvictedToMakeRoom` | A full cache evicts the unpinned buffer used longest ago, and nothing that is pinned. |
| `AnOutputPastTheBudgetFailsAndHoldsNothing`, `AnAllocatorWithNoRoomFailsTheOutput` | An output with no room fails and leaves nothing allocated. |
| `Small_WorkerBufferCacheHostShare.AFullSpaceEvictsOnlyItsOwnBuffers`, `AnAllocatorWithNoRoomEvictsOnlyInItsSpace` | Room in one space is made by evicting from that space. |
| `AnOutputOfAnotherSizeReplacesTheCachedBuffer` | An output of a new size gets memory of its own and the old memory goes. |
| `AnOutputOfABufferItsTaskReadsTakesTheInputsMemory` | The output has the input's address and starts with its bytes. |
| `ACommitLetsOlderCopiesInOtherSpacesGo`, `ADiscardedOutputServesNoVersion` | A commit lets older copies go; a discarded output serves no input and is not counted as an eviction. |

### Pulls

| Test | What it proves |
| --- | --- |
| `AWholePullIsKeptWithTheBytesTheMasterSent` | Three chunks in order make the buffer. |
| `Regression_AChunkReachesDeviceMemoryThroughTheDevice` | The bytes are in the device's memory and the address the host sees was not written. |
| `Regression_ANewerVersionLeavesTheBytesOfAPinnedOlderOne` | A pull of a newer version goes into other memory while a task reads the older one. |
| `Regression_ChunksOfAnEarlierRequestDoNotEndAPull` | Chunks a pull does not need next change nothing. |
| `Small_WorkerBufferCacheBadChunk.EndsThePullAndHoldsNothing`, `AChunkTheDeviceRefusesEndsThePull` | A chunk past the end, one flagged last too early, one of another size and one the device refuses each end the pull as `Aborted`. |
| `AnAbortEndsTheOpenPull`, `AbortingEveryPullKeepsTheBuffersHeld`, `ClearCancelsTheOpenPull` | What ends a pull, and what stays. |
| `ASecondReadOfAPulledBufferNeedsNoPull`, `ASecondRequestJoinsAnOpenPull`, `APullGoesOnWithoutTheTaskThatOpenedIt` | One version is pulled once. |
| `Small_WorkerBufferCacheIdleTime.APullNobodyAnswersEndsAfterTheTimeout`, `AChunkOfAnyBufferStartsTheTimeoutOver` | A pull ends as `TimedOut` when the idle timeout has passed since it was opened, or since the last chunk of any buffer. The clock of the cases moves a millisecond at each reading, so the wait ends on one thread. |

### Between memory spaces

`Small_WorkerBufferCacheRoutes` runs its cases from the host to a device, from a device to the host and
between two devices.

| Test | What it proves |
| --- | --- |
| `AVersionHeldElsewhereIsCopiedNotPulled`, `APullJoinedFromAnotherSpaceIsCopiedOver` | A version that is, or is about to be, in another space is copied over. |
| `Small_WorkerBufferCacheLarge.ACopyBetweenDevicesInPiecesKeepsEveryByte` | A buffer larger than the staging memory arrives whole. |
| `AVersionThatCannotBeCopiedIsPulled` | A copy the device refuses turns into a pull. |
| `ClearDuringACopyLeavesTheTaskItsBytes` | `clear()` in the middle of a copy leaves the task its bytes and the cache none. |

## test_operand_pinner.cpp

`OperandPinner` on a cache of 64 bytes and the worker's end of a `TestSupport::ExecutorFabric`.

| Test | What it proves |
| --- | --- |
| `ABufferReadAndWrittenHasOneAddress` | An output the job also reads has its input's address. |
| `AnOutputWithoutRoomIsNamed` | The failure names the output, `AllocationFailed` and what to report, and pins nothing. |
| `AnInputOfALostMasterFailsAtOnce` | A request that cannot be sent ends the pull without a wait. |
| `Medium_OperandPinner.EveryInputIsAskedForBeforeTheFirstIsWaitedFor` | With nobody answering, the master has received both requests of a two-input job. |

## test_dispatch_executor.cpp

`Small_DispatchExecutor` runs the executor on `Runtime::create_host()` with host kernels and reads the
replies at the master end of a `TestSupport::ExecutorFabric`.

| Test | What it proves |
| --- | --- |
| `Small_DispatchExecutorTinyCache.OutputAllocationFailureFailsTheTask` | An output larger than the cache fails its task, and the next one runs. |
| `Small_DispatchExecutorTinyCache.Regression_AJobThatDoesNotFitBesideTheBatchRunsAfterIt` | A job with no room beside the batch runs in the next one. |
| `AJobThatDoesNotFitWhileTheWorkerStopsIsReported` | Such a job is reported as `ShuttingDown` when `stop()` came first. |
| `KernelSeesBufferSizesAndTheOutputLeavesInChunks`, `OutputStreamEndsWithTheResult` | The kernel's views have the buffers' sizes; the chunks come first and `TASK_RESULT` last. |
| `Regression_AHostKernelIsHandedHostMemory` | Both views of a host kernel are in host memory. |
| `Regression_AnOutputOfALostMastersTaskIsNotKept` | An output whose master went away during the kernel is in the cache for no one. |
| `AnOutputThatCannotBeReadFailsTheTask` | A refused copy of the output reports `KernelFailed` and keeps nothing. |
| `AReleasedOutputStillStreamsItsOwnCopy` | A release before the stream is read frees the cache, and the stream keeps its bytes. |
| `DispatchNamingAMissingDeviceFailsTheTask`, `KernelThatThrowsFailsTheTaskAndTheWorkerLives` | Each fails its own task, and the next one runs. |
| `Small_DispatchExecutorWithoutQueues.PartIsRefusedAsPartUnsupportedAndNeverRuns`, `PartWithoutPartKernelIsPartUnsupportedNotUnknownOperation` | A part ends as `PartUnsupported` on a worker without queues and for an operation without a part kernel. |
| `AHostRuntimesEngineRunsNoQueueBody` | `runs_queue_bodies()` is false on a host runtime, the fact the worker agent sets `has_device_queues` from. |
| `GenericLambdaRegistersAsAHostKernel` | A generic lambda is accepted and runs. |
| `DispatchesWritingOneBufferRunOneAfterTheOther`, `ADispatchReadingAQueuedOutputRunsAfterIt` | Two writers of one buffer keep their order, and a reader of a queued output opens the next batch. |
| `Regression_AResultLeavesBeforeTheRestOfItsBatchEnds` | The job of a short kernel is settled while a second job of the same batch is still inside its kernel. |
| `PartsThatUpdateOneOperandShareABatch` | Two parts that each read what the other writes are taken into one batch. |

## test_dispatch_plan.cpp

The file tests the pure decisions of the executor. It needs no thread, no device and no transport.

| Test | What it proves |
| --- | --- |
| `Small_DispatchPlan.ADispatchIsQueuedWhileTheQueueHasRoom` | A queue below its bound queues the dispatch. |
| `Small_DispatchPlan.AFullQueueRefusesTheDispatch` | A queue at its bound answers `QueueFull`. |
| `Small_DispatchPlan.AStoppingExecutorAnswersStopping` | A stopping executor answers `Stopping`, full or not. |
| `Small_DispatchPlan.AJobWithAKernelAndAUsableDeviceRuns` | A known kernel on a device the worker has runs. |
| `Small_DispatchPlan.AnUnknownOperationIsNamedBeforeTheDevice` | The kernel is judged before the device. |
| `Small_DispatchPlan.ADeviceTheWorkerDoesNotHaveIsNamed` | A device index at or above the count is `DeviceMissing`. |
| `Small_DispatchPlan.AJobReadingABufferTheBatchWritesOpensTheNextBatch`, `AJobReadingNothingTheBatchWritesJoinsIt` | The batch order rule. |
| `Small_DispatchPlan.TheChunkSizeIsAtMostWhatOneFrameCarries` | A large size is cut to one frame, and 0 takes the same size. |
