# offload_coordination tests

The tests of the `offload_coordination` module, mirroring `modules/extension/offload_coordination/`.
`tests/extension/offload_coordination/CMakeLists.txt` builds them into
`sr_extension_tests`. `sr test` runs them with the rest; `sr run
sr_extension_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes. No
test needs a device. Every one is small except `Medium_WorkerDirectory`, which starts a second thread.

## Helpers

| File | What it holds |
| --- | --- |
| `offload_rig.hpp` | `OffloadRig`, the fixture that joins the module's units to a master endpoint with one registered worker, and `FullQueueRig`, the same over a master that refuses every send |
| `recording_part_end.hpp` | `RecordingPartEnd`, a `PartEnd` that keeps what each part ended with |

### OffloadRig

The master is the threadless master endpoint of an `InProcessFabric`, and each worker a threadless
worker endpoint whose `RecordingTransportEvents` keep what the master sent. Every endpoint posts its
pump rounds to one `SeededExecutor` and reads a `ManualClock`. A test steps the executor and reads the
dispatches after a `PING` queued behind them has arrived, since control frames to one peer keep their
order. The worker of every test is named `worker`; `connect_second_worker()` adds one named `second`.
Both register through `TestSupport::register_worker()` with one device, one kernel and eight slots.

The rig shares two buffers, each a `std::array<float, 16>` placed on device 0 of the master's two;
`FakeInstanceMemory` copies their bytes and an `InMemoryPlacementMemory` names the device of a buffer a
test records. The policy is `InMemoryOffloadPolicy`, which picks the first worker offered and counts its
calls, and the sink is `InMemoryOffloadSink`, which a test binds when a node goes back or a run ends.

## test_offload_dispatcher.cpp

The file tests `OffloadDispatcher`: where a node offered by the pool goes, and what stays unchanged when
it goes nowhere. Each unit it calls has a file of its own below.

| Test | What it proves |
| --- | --- |
| `AttemptCapDeclinesWithoutClearingOffloadable` | At `K_MAXIMUM_OFFLOAD_ATTEMPTS` the dispatcher returns false before it asks the policy and leaves `offloadable` and the count. A local completion sets the count to 0 and the next offer dispatches, so the cap holds for one run (finding N3). |
| `RefusedSendUndoesThePendingEntry` | On a master that refuses every send the pending table is empty, the worker carries no task, `try_offload()` returned false and `send_queue_full` and `declined` are 1. |
| `Regression_ARefusedSendOffersTheHeldNodesAgain` | On the same master a node held for a slot goes back to the sink, because no result will come that would wake it. |
| `StoppedCoordinatorDeclines` | With the pending table closed the policy is asked once, `insert()` refuses and the slot is free again. With the directory closed too the policy is not asked. No frame leaves in either state. |
| `DynamicNodeResolvesItsLiveLists` | A node with live lists dispatches the buffers the lists name at the call, and after they swap the other way round; its local completion raises the buffer in `live_writes` alone (finding D3). |
| `Regression_ANodeWithAWindowOfThisStepIsDeclined`, `ALateBoundNodeOverItsWholeWidthMayLeave` | A late-bound node whose step sets a count or a base of its own is declined with no attempt counted and no version raised; with no window set it is dispatched. |
| `ATaskOverABufferWithNoInstanceIsDeclined` | A buffer retired between the marking and the dispatch leaves nothing sent, nothing pending and no slot taken. |

### Rules

| Test | What it proves |
| --- | --- |
| `Regression_EachPlanPlacesByItsOwnRules` | Two nodes stand for two plans, marked in turn under rule sets that name `worker` and `second`. Offered in turn twice, each goes to the worker of its own set and the policy is never asked. |
| `FailRuleRefusesAnUntaggedNodeNamingTheRule` | Under `Fail` a rule that names the worker ends the run of an untagged node with `InvalidArgument`, naming the rule and the missing operation. |
| `AFailRuleWithNoSinkBoundLeavesTheNodeToThePool` | Before a sink is bound the refused node stays with the pool. |
| `LocalRuleRunsNodesThatCannotTravelAndWarnsOnce` | Under `Local` two untagged nodes and one with an unshared output run on the master, and each reason is logged once over two rounds. |
| `AFailRuleRefusesItsNodeWhenItsAttemptsAreSpent`, `AWaitRuleRunsItsNodeHereWhenItsAttemptsAreSpent` | At the cap `Fail` ends the run with `InvalidState`, and `Wait` runs the node on the master at once, holds nothing and logs one WARN. |
| `Regression_ARefusedNodeStartsItsNextRunWithNoAttempts` | A node refused at the cap under `Fail` is dispatched when it is offered again. |
| `FailRuleRefusesANodeThatCoversOnlyAWindow`, `FailRuleRefusesANodeWithAWindowOfThisStep`, `FailRuleRefusesANodeWhosePartsArePlaced` | Under `Fail` a node that writes a window, one a step gave a window and one the plan cut each end with `InvalidArgument` and a message that names the cause. |
| `NodeWithoutARuleOutOfAttemptsIsDeclined` | At the cap a node no rule won is declined, with no error and no WARN. |

## test_offload_marker.cpp

The file tests what one marking pass decides for each node, and its one WARN, read through the sink of
the log.

| Test | What it proves |
| --- | --- |
| `OnePassWarnsOnceForTheNodesThatStay` | One pass over an offloadable node, one whose operation no worker has, one with an unshared output, an untagged one and a null slot logs one WARN that counts the op-tagged nodes that stay by reason and names the first operation. |
| `APassWithNothingLeftHereLogsNothing` | A pass whose op-tagged nodes may all leave logs nothing. |
| `AnUntaggedNodeKeepsAStateOnlyForAWriteThatIsShared` | A node that writes no shared buffer gets no `OffloadState`, so its completion returns after one null check. |
| `ANodeThatWritesOneBufferTwiceStays`, `ANodeThatUpdatesABufferInPlaceMayLeave` | A buffer listed twice among the writes, fixed or live, keeps the node here and is counted; the same buffer as an input and an output does not. |
| `Regression_ANodeThatWritesPartOfABufferStays`, `ANodeThatNamesEveryByteOfItsBufferMayLeave` | A window smaller than the buffer keeps the node here and is counted; one that covers it does not. |
| `Regression_ANodeWhosePartsArePlacedStaysWithoutAWarning` | A node the plan cut does not also leave whole, and no WARN counts it. |

## test_current_handles.cpp

| Test | What it proves |
| --- | --- |
| `AFixedNodeNamesItsBuffersAtTheirNewestVersion` | A buffer raised after the marking is read at its newest version. |
| `ADoubleBufferedNodeNamesWhatItsListsHoldNow` | The live lists are read at the call. |
| `ABufferThatIsNotSharedLeavesNothingHeld` | One buffer that was unshared after the marking leaves no handle at all. |
| `TheInputBytesAreThoseOfEveryBufferRead` | The bytes count the inputs and no output. |
| `AReusedObjectHoldsOnlyTheLastNode` | A second read forgets the node before it. |

## test_node_sender.cpp

`Regression_ATaskReadsTheInstancesOfItsNodesDevice` and the test after it let the worker pull an input:
the two instances hold different bytes, so the chunk tells which one was read.

| Test | What it proves |
| --- | --- |
| `ADispatchDescribesItsNodeAndTheVersionItWrites` | The dispatch carries the operation, the name, the parameters and the version the node will write. |
| `TheTaskIsTheProducerOfTheVersionItWrites` | The producer table names the node, the task and the worker for the raised version. |
| `Regression_ATaskReadsTheInstancesOfItsNodesDevice` | A task moves the instances of the device its node would run on here, and not the bytes at the home address. |
| `ATaskReadsTheInstancesOfTheDeviceItsNodeFirstRanOn` | The device of the first dispatch decides, whatever the placement would answer now. |
| `ANodeWithNoDeviceHereStaysBeforeAnAttempt` | A node stated for device 0 over an output on device 1 stays, with no attempt counted and no version raised. |
| `ARefusedSendKeepsTheAttemptAndTheRaisedVersion` | A send the queue refuses counts its attempt and keeps the version it named. |

## test_task_sender.cpp

| Test | What it proves |
| --- | --- |
| `AQueuedTaskIsPendingOnItsWorkerAndArrives` | The pending table owns the node of a task that is on its way. |
| `ATasksOwnDeadlineRunsFromTheMomentItLeaves` | A deadline given with the task counts from the send. |
| `AFullQueueLeavesTheNodeToTheCallerAndIsCounted`, `APeerThatIsGoneLeavesTheNodeToTheCaller` | A refused send leaves nothing pending and answers `Refused`; only the full queue is counted as one. |
| `ATaskOverABufferWithNoInstanceIsRefused`, `AClosedTableRefusesTheTask` | A buffer with no live instance and a closed pending table send nothing. |
| `ATaskARemovalTookOverIsNotTheCallersAnyMore` | When a removal takes the node while the send is refused the answer is `TakenBack`, and the caller keeps no node. |

## test_node_return.cpp

`Regression_ARefusedReofferForgetsTheFirstOffer` binds a sink whose `resubmit()` throws.

| Test | What it proves |
| --- | --- |
| `BeforeASinkIsBoundNoTaskAndNoNodeIsTouched` | With nobody to give a node to, the tasks and the held nodes stay as they are. |
| `AWholeTaskGoesBackWithItsOutputsRaisedAndItsSlotFree` | A whole task frees its slot and raises its outputs before the node's next run. |
| `APartGoesToItsEndAndRaisesNothing` | A part goes to its `PartEnd` and keeps the version its neighbours write. |
| `AResubmittedTaskOffersTheHeldNodesAgain`, `AReturnedSlotIsFreeAndOffersTheHeldNodesAgain` | Each slot that frees is offered to a held node. |
| `EveryHeldNodeIsOfferedAgainInTheOrderItWasHeld` | The held nodes go back in order, and a hold decided before that is `Stale`. |
| `Regression_ARefusedReofferForgetsTheFirstOffer` | A node the sink refuses loses its scheduling reference and its first offer. |
| `ACompletedNodeReachesTheSinkWithNoAttemptLeft`, `AFailedNodeReachesTheSinkWithItsErrorAndNoAttemptLeft` | Both ends reach the sink, and the node's next run counts its dispatches anew. |

## test_local_completion.cpp

| Test | What it proves |
| --- | --- |
| `ANodeRaisesOnlyItsSharedWrites` | A node that ran here raises the shared buffers it wrote and no other. |
| `TheNodeIsTheProducerOfTheVersionItWrote` | The producer table names the node, with the master as holder. |
| `ANodeWithLiveListsRaisesWhatTheyNameNow` | A double-buffered node raises what its live list names at its end. |
| `ANodeThatMayNotLeaveStillRaisesWhatItWrote` | A node that wrote one buffer twice, or a part of one, raises it once. |
| `ANodeWhosePartsArePlacedRaisesWhatTheyWrote` | The end of a cut node raises the buffer its parts wrote. |
| `ANodeThatEndsHereHasNoAttemptLeft` | The next run counts its dispatches anew. |

## test_result_settler.cpp

| Test | What it proves |
| --- | --- |
| `AWholeResultCompletesItsNode`, `AWholeResultOffersTheHeldNodesAgain` | A whole result completes its node, whose data the master then holds, and offers its slot. |
| `ASuccessWithoutItsOutputRunsTheNodeAgain`, `AFailedResultRunsTheNodeAgainAndSaysWhy` | A success whose output never came whole and a failure both run the node again, and one line says why. |
| `AResultOfATaskThatIsNotOutChangesNothing` | A result nobody waits for changes nothing. |
| `Regression_ATornResultEndsTheRunAndIsNotRunAgain`, `ATornResultOffersTheHeldNodesAgain` | A half-written update ends the run with one `DeviceLost` that names the node and gives no node back; the version rises past the one the worker holds, and the slot is offered. |
| `AWholePartCompletesThroughItsPartEnd`, `ATornPartEndsItsRunThroughItsPartEnd` | A part ends through its `PartEnd` and never through the sink. |
| `AWorkerThatRunsNoPartIsRefusedFurtherParts` | A worker that answers `PartUnsupported` gets no part again, and this one runs here. |

## test_offload_attempts.cpp and test_rebuild_order.cpp

| Test | What it proves |
| --- | --- |
| `ANodeAtTheLimitCountsAnew`, `ANodeWithoutAStateGetsNone` | `clear_attempts()` sets the count of a node to 0 and gives no state to a node that has none. |
| `ProducersOfLostInstancesRunFirstInHandleOrder` | `order_for_rebuild()` puts the producers of lost instances first in handle order, each once; the rest follow in their order, and an instance whose producer is absent is counted. |

## test_worker_admission.cpp

| Test | What it proves |
| --- | --- |
| `ARegistrationMakesAWorkerAndTellsItTheTerms`, `AWorkerThatRegistersGetsTheHeldNodesOffered` | `REGISTER` registers the worker, answers `WELCOME` with the terms in force and offers the held nodes. |
| `Regression_AWorkerTakesNoTaskBeforeItsWelcome` | A worker does not count as alive while its own `WELCOME` is sent, so no task overtakes it. |
| `ASecondRegistrationIsAnsweredWithAnotherWelcome` | A worker whose `WELCOME` was lost gets it again and stays registered. |
| `AnExpectedPeerIsConnectedAndNotRegistered`, `OnlyRegisterAndGoodbyePassBeforeAWorkerRegisters`, `NothingPassesFromAPeerThatIsUnknownOrGone` | Which frames `admits()` lets through at each step from a connection to its end. |
| `ARegistrationOfAPeerTheDirectoryForgotRegistersNobody` | A `REGISTER` whose peer is gone registers nobody and gets no answer. |

## test_refused_connections.cpp

The file drives `RefusedConnections` with a `ManualClock` and reads its lines from a log capture.

| Test | What it proves |
| --- | --- |
| `AWrongSecretAndAnotherVersionAreCountedApart` | A wrong proof and another version have a counter each, and the other causes raise neither. |
| `ALineNamesTheAddressTheCauseAndTheDetail` | The WARN of a refusal names the address, the cause and the text the transport gave. |
| `AFloodOfOneCauseWritesOneLineInTenSeconds` | Refusals of one cause write one line in 10 s, and the next line says how many it left out. |
| `AFloodOfOneCauseLeavesTheLineOfAnother` | The spacing is kept per cause. |

## test_peer_departure.cpp

| Test | What it proves |
| --- | --- |
| `ALostWorkersTasksGoBackAndOneLineSaysWhy`, `AVersionOnlyTheWorkerHeldIsRecordedAsTheMastersAgain` | The tasks of a lost worker run again, the master is recorded as holder of the versions only the worker held, and one WARN names the worker and the cause. |
| `ASecondCallForThePeerChangesNothing` | The loss a close brings after it changes and logs nothing. |
| `AGoodbyeClosesTheConnectionAndItsReasonIsLogged` | The reason and the text of a `GOODBYE` are logged. |
| `AMalformedFrameIsCountedWhoeverFoundIt`, `AFrameWhoseSealFailsIsCountedAndLogged` | Bytes the transport or a handler cannot read raise `closed_malformed`, and so does a frame whose seal fails. |
| `APeerThatNeverRegisteredIsNoWorkerLost`, `AStrangerThisSideClosedIsLoggedOnlyAtDebug` | A peer that never registered raises no `workers_lost`, and one this side closed has its line already. |
| `Regression_AMasterThatLeavesSaysGoodbyeToEveryPeer` | `dismiss_all()` sends `GOODBYE` with the reason `Detach` to a worker and to a peer that never registered. |
| `AWorkerSentAwayIsNotLostAndItsTasksStayPending`, `PeersThatStayPastTheLimitAreCountedInOneWarning` | The loss after a `GOODBYE` of the master raises no `workers_lost`, returns no task and logs no WARN; peers that stay past the limit are counted in one. |
| `APeerThatConnectsWhileTheMasterLeavesIsSentAway`, `APeerThatConnectsToAServingMasterStays` | `dismiss_if_leaving()` says `GOODBYE` after `dismiss_all()` and nothing before it. |

## test_worker_directory.cpp

The file tests `WorkerDirectory` with fixed points of time and a chooser that notes what it was shown.

| Topic | Tests | What they prove |
| --- | --- | --- |
| Standing | `APeerStandsUnknownConnectedRegisteredAndUnknownAgain`, `APeerThatIsNotConnectedDoesNotRegister`, `ARegisteredWorkerTakesTasksOnceItIsOpened`, `AConnectedPeerIsNotOpened`, `ASecondRegistrationOfAWorkerChangesNothing`, `OnlyARegisteredWorkerHasAnIdentity` | A peer registers once, only while it is connected, and only then has an identity. |
| Time to register | `TakeUnregisteredListsNobodyAtTheLimitAndThePeerAfterIt`, `TakeUnregisteredCountsFromTheConnectOfEachPeer`, `TakeUnregisteredIgnoresTheFramesASlowPeerKeepsSending`, `TakeUnregisteredNeverListsARegisteredWorker`, `TakeUnregisteredListsEachPeerOnce` | The time runs from the peer's own connection, buys nothing by sending frames, and lists each late peer once. |
| Removal | `RemovePeerReportsAnUnregisteredPeerByItsEndpoint`, `RemovePeerReportsAWorkerByNameAndEndpoint`, `RemovePeerOfAPeerAlreadyRemovedFindsNothing` | A peer is removed once, and what is reported of it is what it registered with. |
| Waits | `WaitForZeroWorkersIsReachedAtOnce`, `WaitForAWorkerNobodyRegisteredTimesOut`, `WaitForWorkersIsReachedAtOnceOnceTheCountIsAlive`, `Medium_WorkerDirectory.WaitForWorkersWakesOnRegistration`, `Medium_WorkerDirectory.CloseWakesAWaiterWhoseCountWasNotReached` | A wait ends with its count, its timeout or the close (finding DIST-10). |
| Wait for the last peer | `WaitUntilEmptyCountsThePeersThatStay`, `WaitUntilEmptyEndsAtOnceWithoutAPeer`, `Medium_WorkerDirectory.WaitUntilEmptyWakesOnTheLastRemoval` | The wait returns the number of peers left when its time has passed, and 0 as soon as the last peer is removed. |
| Slots | `AChooserSeesTheAliveWorkersByRisingId`, `ASlotIsCountedOnTheChosenWorker`, `AFullWorkerTakesNothingMoreWhateverIsChosen`, `APositionPastTheWorkersTakesNoSlot`, `FreeSlotFreesOneSlotAndNeverGoesBelowNone` | The directory counts the slot under its lock, whatever a chooser answers. |
| Silence | `TakeSilentLeavesAWorkerThatIsAtTheLimit`, `TakeSilentListsTheSilentWorkerOnce`, `ATakenWorkerCountsForNothing`, `LateFrameDoesNotBringATakenWorkerBack`, `RemovePeerReportsATakenWorkerAsRegisteredAndUncountsItOnce` | A worker past the limit is listed once and counts, runs and takes nothing from then on. |
| What is read | `SnapshotListsOnlyAPeerThatRegistered`, `SnapshotReportsWhatTheWorkerSent`, `SnapshotCarriesTheFactsOfTheWorker`, `SupportsNoOperationNoWorkerSent` | The snapshot holds the figures of the worker's last frames and the facts it registered with. |
| Devices | `AListedDeviceKeepsItsPlaceItsKeyAndItsProfile`, `AWorkerRefusedPartsListsNoDeviceAndStaysAWorker`, `TheDeviceGenerationRisesOnlyWhenTheListedDevicesMayChange` | A device is listed with its place, key and profile until its worker refuses parts. The generation rises when a worker comes, refuses parts or goes, and not at a `PONG`, a heartbeat or a second refusal. |
| Link | `TheBandwidthOfATransferIsMeasuredFromItsFirstChunk`, `ATransferOfOneChunkMeasuresNothing` | 4000 bytes within 2 ms after the first chunk are 2 000 000 bytes per second. |
| Close | `AClosedDirectoryHasNoWorker`, `AClosedDirectoryReachesNoCount`, `AClosedDirectoryRegistersNoPeer`, `CloseUncountsAWorkerOnceAndKeepsItsSession`, `AClosedDirectoryListsEveryConnectedPeer` | A closed directory shows, counts and registers nobody (finding QC-36), and still lists each connected peer by rising id. |

## The choosers

`test_worker_chooser.cpp` tests what a `WorkerOffer` answers of itself: `AWorkerBelowItsLimitHasRoom`,
`AWorkerAtItsLimitHasNoRoom`, `AWorkerThatTakesNoJobHasNoRoom` and `AWorkerRunsTheOperationsItListed`.
The three files below run each chooser over a real `WorkerDirectory`.

### test_policy_pick.cpp

| Test | What it proves |
| --- | --- |
| `TheNamedWorkerTakesTheNode`, `APolicyThatNamesNobodyTakesNoSlot`, `AWorkerThePolicyWasNotShownIsNotPicked` | One slot is taken on the worker the policy names, and none when it names nobody or a worker it was not shown. |
| `ThePolicyIsToldTheOperationAndTheBytes` | The policy gets the operation and the bytes of the inputs. |
| `AWorkerWithoutTheKernelIsNotShown`, `ANodeWithNoOperationIsShownToNobody`, `ThePolicyIsNotAskedWhenNoWorkerCanTakeTheNode` | The policy sees only workers that can take the node, and is not asked when there is none. |

### test_target_pick.cpp

| Test | What it proves |
| --- | --- |
| `ATargetFindsTheWorkerWithItsLabelAndTheDeviceOfItsKind`, `TheLowestIdWithRoomTakesTheNode` | A rule's target finds its worker and its device; among several with room the lowest id takes the node. |
| `ATargetWhoseWorkerHasNoFreeSlotIsBusy`, `Regression_ATargetWhoseWorkerTakesNoTaskIsAbsent` | A full worker is `Busy`; one that takes no task at all is `Absent`, since no slot of it ever frees. |
| `ATargetWithoutItsMachineItsDeviceOrTheKernelIsAbsent`, `AClosedDirectoryAnswersAbsent` | Without its machine, its device, the kernel or an open directory a target is `Absent`. |
| `AWorkerThatReconnectsIsFoundByItsNewFacts`, `Regression_TwoWorkersOfOneNameKeepTheirOwnFacts` | The facts belong to the connection: a new registration brings new ones, and two workers of one name keep their own. |

### test_device_pick.cpp

| Test | What it proves |
| --- | --- |
| `AKeyIsAnsweredWithThePlaceOfItsDevice` | The answer is the device's place in the worker's list. |
| `Regression_APartTakesOneOfItsWorkersSlots`, `APartForADeviceItsWorkerLacksTakesNoSlot` | A part takes one slot, as a task does, and none for a device its worker lacks. |
| `AWorkerRefusedPartsGetsNoFurtherPart`, `APartOfAWorkerThatIsGoneIsNotPicked` | A worker that refused parts, or is gone, gets none. |

## test_transfer_frames.cpp

| Test | What it proves |
| --- | --- |
| `APullIsAnsweredWithTheBytesOfItsVersion` | A pull gets the bytes of the version it names. |
| `AnOutputOfAPendingTaskLands`, `AChunkOfATaskThatIsNotOutWritesNothingAndIsCounted` | A chunk lands only for a task that is out; any other writes nothing and is counted. |
| `AChunkThatCannotFitClosesItsWorker` | A chunk past the end of its buffer ends the worker's session. |
| `AnAbortTakesBackWhatLanded`, `AnAbortOfAnotherVersionChangesNothing` | An abort of the version the task writes leaves its output incomplete; one of another version changes nothing. |

## test_buffer_sharing.cpp

| Test | What it proves |
| --- | --- |
| `ABufferOfThisMachineIsShared`, `ABufferOfAnotherMachineIsNotSharedAndOneLineSaysSo` | Only a buffer this machine owns is shared; another one is left to its owner with one WARN. |
| `ARetiredBufferIsReleasedOnEveryWorker`, `ABufferThatWasNotSharedIsRetiredWithoutAFrame`, `ARetiredBufferHasNoProducerAnyMore` | Every worker is told to drop a retired buffer it could hold, and no record keeps its producer. |

## test_offload_handles.cpp and test_task_description.cpp

| Test | What it proves |
| --- | --- |
| `Small_OffloadHandles.InputsThenOutputs` | The two views split the handles at the input count. |
| `Small_OffloadHandles.TheRecordOfAStateIsFoundAgain` | `of()` returns the record a node's state carries, and null for a state without one. |
| `Small_TaskDescription.OnlyTheParametersUpToTheLastNonZeroTravel` | Trailing zero parameters are not sent and a zero inside the list is; a task with no parameter sends none. |
| `Small_TaskDescriptionFields.TheNameAndTheOperationTravel` | The description carries the task's name and operation. |

## test_rule_placement.cpp

The tests run `RulePlacement` over a directory where no worker registers, on a master named
`master` with the label `zone=a`, at fixed points of the steady clock.

| Test | What it proves |
| --- | --- |
| `Small_RulePlacement.RuleForTheMasterRunsLocally` | A rule whose label names the master gives `RunLocally`; a rule for another machine does not name the master. |
| `Small_RulePlacement.LocalRunsAnAbsentTargetOnTheMaster` | An absent target under `Local` gives `RunLocally`. |
| `Small_RulePlacement.WaitEndsAtTheBoundFromTheFirstOffer` | Under `Wait` the end stays first offer plus bound across offers, and an offer at that end gives `RunLocally`. |
| `Small_RulePlacement.FailNamesTheRuleAndTheTarget` | Under `Fail` the error is `InvalidState` and names the rule, else its position, and the target. |
| `Small_RulePlacementDevice.Regression_ADeviceOnlyRuleTheMasterLacksIsNotTheMasters` | On a master with one CPU, a rule for a GPU or for device 1 does not name the master, and a rule for a CPU does. |
| `Small_RulePlacement.Regression_AHugeWaitBoundWaitsUntilTheLatestTime` | A `Wait` bound of `milliseconds::max()` waits until `steady_clock::time_point::max()` instead of overflowing the sum. |
| `Small_RulePlacement.FailRefusesANodeThatCannotTravel` | Under `Fail` a node that cannot travel gets `InvalidArgument` or `InvalidState` by cause, and the message names the rule. |
| `Small_RulePlacementUnreachable.RunsANodeThatCannotTravelOnTheMaster` | Under `Local` and under `Wait` a node that cannot travel runs on the master at once and is not held. |

## test_held_nodes.cpp

The tests hold real nodes that no graph runs, at fixed points of the steady clock.

| Test | What it proves |
| --- | --- |
| `FirstOfferIsKeptUntilForgotten`, `DrainForgetsTheFirstOffers` | A node's first offer stays until `forget()` or `drain()`. |
| `TakeExpiredReturnsOnlyTheEndedWaits` | `take_expired()` returns the waits that ended and leaves the rest. |
| `EarliestFollowsTheRemainingHolds` | `earliest()` is the end of the soonest remaining wait, or the clock's maximum when nothing is held. |
| `TakeAllReturnsTheRestAndEmptiesTheTable`, `DrainReturnsTheHeldNodes` | Both return the held nodes and empty the table. |
| `CloseRefusesALaterHold`, `HoldAfterAReleaseIsStale` | A hold after `close()` is refused, and one whose decision came before a `take_all()` is `Stale` and keeps nothing. |

## test_handle_ownership.cpp

| Test | What it proves |
| --- | --- |
| `AnOwnedHandleIsOwned` | A handle minted on the given machine is `Owned`. |
| `AForeignHandleIsForeign` | A handle of another machine is `Foreign`. |
| `TheNullHandleHasNoOwner` | The null handle is `Null`. |
| `ClassifyIsAPureFunctionOfItsArguments` | The same handle and machine give the same status; the machine argument decides. |

## test_producer_table.cpp

| Test | What it proves |
| --- | --- |
| `SettlingAWholeResultNamesTheMasterAsHolder` | A remote record names the node, task, version and worker; `settle()` moves the holder to the master and keeps the producer. |
| `SettleOfAnotherTaskOrVersionChangesNothing` | A settle of another task id or an older version leaves the worker as holder. |
| `AnOlderVersionDoesNotReplaceANewerRecord` | A remote record of version 3 does not replace a local record of version 4. |
| `LoseNamesTheWorkersVersionsInHandleOrderOnce` | `lose()` returns only the versions the lost worker alone held, in handle order; a second call returns none, and other workers' records stay. |
| `ForgottenHandleHasNoProducer` | A forgotten handle has no record and is not reported lost. |

## test_device_profile_wire.cpp

| Test | What it proves |
| --- | --- |
| `AReportedProfileComesBackWithEveryField` | A profile sent through `reported_profile()` comes back from `profile_of()` with its capacity, base throughput, per-kind throughput and power. |
| `ADeviceThatReportedNoProfileGetsTheDefaultOfItsKind` | A device whose `REGISTER` carried no profile gets `default_profile()` of its kind and memory. |

## test_worker_executor_source.cpp

| Test | What it proves |
| --- | --- |
| `ADirectoryWithNoWorkerListsNoExecutor` | A directory with no worker offers a plan nothing. |
| `EachDeviceIsNamedByWorkerAndKeyWithAPoolOfItsOwn` | Each device of each worker is one executor, named by worker and key, with a memory pool of its own. |
| `ALinkIsPricedByItsRoundTripAndItsBandwidth` | A transfer costs half the round trip and its bytes over the measured bandwidth; before a transfer the link counts as 1 Gbit/s. |
| `TheWorkersKnowABufferWhileItIsShared` | `knows()` is false before a buffer is shared, true while it is and false after. |
| `TheGenerationMovesWhenAWorkerRegisters` | A registration moves the generation of the source. |

## test_worker_part_runner.cpp

`Small_WorkerPartRunner` runs a `WorkerPartRunner` over a directory with no worker, a master endpoint
of an in-process fabric that never starts, and a `PartSink` double that records each part handed back.

| Test | What it proves |
| --- | --- |
| `AQueueOfThisMachineIsNotReached` | `reaches()` refuses a `LocalQueue` and accepts a `WorkerDevice`. |
| `APartForAWorkerThatTakesNoPartIsHandedBackAndNothingIsSent` | A part for a worker the directory does not know goes to `rerun_part()` with its index, nothing is sent or pending, and the node owes two shares: its local event's and the part's. |
| `AnOrderWithNoNodeIsRefused` | An order with no node is an error and hands nothing back. |

`Small_SentPart` registers a worker with one device and four slots on an `ExecutorFabric`, sends the
second of two parts of a node over 64-byte operands cut into rows of 16, and reads the
`TASK_DISPATCH` that arrives.

| Test | What it proves |
| --- | --- |
| `AWrittenOperandIsAnOutputAtItsPositionWithThePartsRuns` | The dispatch carries the part's range, the written operand as an output at its position with the runs `region_of()` gives, and the read operand as an input. |
| `Regression_AnOperandThePartUpdatesIsAlsoItsLastInput` | Of three operands the middle one is read and written: it is the output, and the inputs are the other two and then it, at its version before the part. |
| `ABufferThePartAlsoReadsAsAnotherOperandIsNamedOnce` | A buffer that is both the updated operand and a second one that is only read appears once among the inputs. |
| `APartOverABufferThatIsNotSharedIsHandedBack` | Nothing is sent or pending, the part goes to `rerun_part()`, and the worker's slot is free again. |
| `Regression_APartTakesASlotOfItsWorkerUntilItComesBack` | A sent part counts as one task of its worker, and `NodeReturn::resubmit()` brings the count back to 0. |
| `Regression_APartForAWorkerWithNoFreeSlotIsHandedBack` | With every slot taken the part is not sent, and the count stays at the worker's limit. |
| `APartThatDoesNotLeaveOffersTheHeldNodesAgain` | A node held for a slot goes back to the offload sink when the part gives its slot up. |

## test_sink_part_end.cpp

Two `PartSink` doubles that record each call, and one real node no graph runs.

| Test | What it proves |
| --- | --- |
| `Small_SinkPartEnd.EachCallReachesTheSinkBoundLast` | Before `bind()` the sink is null. After two binds, `complete()`, `rerun()` and `fail()` through the `PartEnd` interface reach the second sink, with the node, the index 3 and the error, and the first sink records nothing. |

## compile_offload_coordination_log_category.cpp

The file includes `offload_coordination_log_category.hpp` alone, so the header carries every include it
needs. The header holds a constant, which has no behaviour of its own to test.
