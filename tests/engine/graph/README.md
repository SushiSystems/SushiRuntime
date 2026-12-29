# graph tests

The tests of the `graph` module, mirroring `modules/engine/graph/`.
`tests/engine/graph/CMakeLists.txt` builds them into `sr_graph_test_objects`, linked into `sr_engine_tests`. `sr test` runs them with the
rest; `sr run sr_engine_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## compile_graph_log_category.cpp

The file includes `graph_log_category.hpp` alone, so the header carries every include it needs. The
header holds one constant, which has no behaviour of its own to test.

## compile_refreshable_steps.cpp

The file includes `refreshable_steps.hpp` alone, so the header carries every include it needs.
`RefreshableSteps` is an interface; `ExplicitRecordedGraph` implements it, and the replay tests in
`tests/surface/api/graph/plumbing` reach its refresh through a reused plan.

## test_compiled_graph.cpp

The width of a node is stamped after the node is added, as its name is: the emitters build the
node before they know which of several internal widths it took. The unknown default of a width
and the launched and live widths of a baked or dynamic node are held by
`tests/engine/task/test_node_widths.cpp`.

`Node` is a non-literal type, so `Node{}` cannot be an operand of a `static_assert`; the compiler
reports "non-literal type 'Node' cannot be used in a constant expression".

### `UseBakedFallsBackToTheBakedWidth`

`K_USE_BAKED` means "the rest of the capacity" and is not a count, so it must not be reported as a
measured live width.

## test_task_graph.cpp

The file covers the builder surface of `TaskGraph`: what an add call returns, which registration
index it refuses, and what `compile()` throws for a graph that cannot run. No test submits work, so the device and host callables do
nothing.

### `add_edge`

`add_edge` wires one dependency by hand, a successor entry and one `in_degree` count, which is what
the dependency pass adds for a hazard. The tracker never produces a cycle from region accesses, so
the cycle tests build theirs with it.

### The add calls

All of these run small, since `TaskGraph` takes no context and runs no device code.
`EveryAddReturnsTheNodeItAdded` calls each of the seven add overloads once. The returned reference
must be the node `last_node_added()` reports right after the call, and no two calls may share a
node. What an overload sets on the node has a test of its own: `AddedRegionsLandOnTheNode`,
`LateBindingsLandOnTheNode`, `TheExecutionModeFollowsTheTaskKind`, `LiveIoLandsInTheOffloadState`
and `ANativeNodeSubmitsNoDeviceWork`.

### `AReturnedNodeTakesItsRegistration`

A node added with a registration carries it, and one added without draws the index
`last_node_added()->registration_index` reports. The name, width and placement written through the
returned reference are held by `BakedWidthAndNameStampTheNodeTheyAreSetOn` in `test_compiled_graph.cpp`
and by `tests/engine/task/test_node_placement.cpp`.

### `ARegistrationTheGraphNeverIssuedStops`

`add_node()` on an empty graph is given `K_NO_REGISTRATION`, then, after one `reserve_registration()`,
the index one past it. Both stop the process. The first line must name the call, the index, the
count issued and `reserve_registration()`.

### `EveryAddOverloadStopsOnAnUnissuedRegistration`

Six of the seven add overloads are each given index 7 on a graph that issued none, and each stops
the process; the test above covers the seventh.

### `AReservedRegistrationIsAcceptedTwice` and `AnIndexANodeDrewMayBeShared`

Two nodes take one reserved index. Separately, a node is given the index an earlier node drew, which
the graph also issued, and that index differs from the reserved one.

### `TheCompiledPlanOwnsTheReturnedNodes`

The references stay valid across `compile()`: the plan's `all_nodes` holds the same two objects.

### `CompileWithNoRootReturnsInvalidGraphNamingANode`

Two nodes that wait on each other leave no root. `compile()` returns `ErrorCode::InvalidGraph` and a
message with the node count and one of the two, named by its label and registration index.

### `CompileWithACycleBehindARootReturnsInvalidGraphNamingANode`

A third node with no dependency gives the graph a root, so only the drain check finds the cycle. The
message must count 2 of 3 nodes and name a cycle member. Which member follows the order of
`all_nodes`, so the test accepts either and rejects the root.

### `AGraphCompilesAfterAFailedCompile`

A failed `compile()` leaves the builder empty and usable: one node added afterwards compiles into a
plan of one node and one root.

### `RestartAfterACompiledBuildIssuesTheIndicesOfANewGraph` and `RestartAfterAnAbandonedBuildIssuesTheIndicesOfANewGraph`

`record_steps` records one reserve and three adds and returns the indices they took. A new graph
gives the expected indices. A graph that recorded the same steps, compiled or not, then restarted,
must issue the same ones, and after an abandoned build the plan holds only the new nodes.

### `AGraphOfIndependentNodesCompilesWithEveryNodeARoot`

Three nodes with no edge compile into a plan whose three nodes are all roots, the case in which
`compile()` skips the cycle check.

### `ASecondBuildOfTheSameRecordingAllocatesNoBlock`

200 nodes need more than one block of 64 entry records. After a restart, the same 200 nodes compile
again and `record_blocks_allocated()` does not move.

### `ConcurrentAddsAllReachThePlanWithDistinctIndices`

Four threads add 1000 nodes each at once. The plan holds all 4000, with 4000 distinct registration
indices. It runs medium, since it starts threads.

## test_chain_plan.cpp

The file tests ChainPlan and PendingEvent: an empty plan that does not chain until classified.

| Test | What it proves |
| --- | --- |
| `AnUnclassifiedCompiledPlanDoesNotChain` | A compiled plan no classification has run on does not chain. |
| `APendingEventStartsWithUnknownWidths` | A pending event's widths start unknown. |

## test_single_device_check.cpp

The file tests all_nodes_on_single_device(), which finds the plans whose nodes and buffers all stay on
the default device, the fast path of placement and coherence.

| Test | What it proves |
| --- | --- |
| `Small_SingleDeviceCheck.AcceptsGraphWhoseBuffersAreSolelyOnDefaultDevice` | Nodes whose buffers live on the default device alone take the fast path. |
| `Small_SingleDeviceCheck.RejectsNodeWithStatedPlacementOverride` | A node with a stated placement refuses it. |
| `Small_SingleDeviceCheck.RejectsNodeWithDeclaredSplit` | A node that declares a split refuses it. |
| `Small_SingleDeviceCheck.RejectsWhenPlacementRulesAreActive` | Active placement rules refuse it. |
| `Small_SingleDeviceCheck.RejectsBufferHomedOnAnotherDevice` | A buffer homed on another device refuses it. |
| `Small_SingleDeviceCheck.RejectsBufferWithCopyOnAnotherSpace` | A buffer with a valid copy on another space refuses it. |

## test_recorded_steps.cpp

`CountedSteps` is a recording of one step that sets a flag when it is destroyed and submits nothing.

| Test | What it proves |
| --- | --- |
| `AStepOwnedThroughItsBaseIsDestroyedWhole` | A recording owned through `RecordedSteps` is destroyed whole. |
| `ARecordingGivesNoRefreshUnlessItHasOne` | A recording that does not override `refreshable()` gives no refresh. |
| `ARecordingReportsNoLayoutUnlessItStatesOne` | A recording that does not override `statistics()` reports `RecordedLayout::None`. |
| `AStepIsNeitherCopiedNorMoved` | A recording can be neither copied nor moved, so one plan owns it. |

## test_replay_payback.cpp

Each account is one recording of 1 us and a count of steps that save 100 ns each.

| Test | What it proves |
| --- | --- |
| `UnpaidAccountsInARowStopThePlan` | The last of `K_UNPAID_ACCOUNTS` accounts of one step in a row answers that the plan stops, and none before it. |
| `AnAccountThatSavesWhatItCostIsPaid` | Accounts of ten steps never stop the plan. |
| `APaidAccountStartsTheCountAgain` | One paid account after the unpaid ones leaves the next unpaid one the first of a new row. |
| `AClosedAccountLeavesNoStepsToTheNext` | The thousand steps of a closed account do not pay for the ones after it. |

## test_replay_recordings.cpp

`FixedSteps` is a recording that holds a count of steps and submits nothing.

| Test | What it proves |
| --- | --- |
| `NewRecordingsHoldNothing` | New recordings hold no step, no launch and no refusal. |
| `KeptRecordingsAreReturnedApart` | A kept step and a kept launch come back apart, each with its own count. |
| `DropForgetsTheRecordingsAndKeepsTheRefusal` | `drop()` forgets both recordings and a failed launch, and keeps the plan's refusal. |
| `ClearForgetsTheRefusalToo` | `clear()` forgets the refusal too. |
| `MarkReboundKeepsTheRecordingsForTheNextRun` | `mark_rebound()` keeps both recordings, forgets a failed launch and marks the plan rebound and reused. |
| `MarkSettledEndsTheReboundStateOnly` | `mark_settled()` ends the rebound state and keeps the plan's reuse. |
| `DropStepKeepsTheLaunch` | `drop_step()` forgets the step and keeps the launch. |
| `ClearForgetsTheReuse` | `clear()` forgets the plan's reuse too. |

## test_compiled_graph.cpp: the node table of a plan

| Test | What it proves |
| --- | --- |
| `Small_CompiledGraph.CapturesOneTableRowPerRegistrationIndex` | The plan builds one row per registration index, with the node's name and operation. |
| `Small_CompiledGraph.APlannedStepHasNoRowAndLeavesNodeZerosMultiplicity` | A planned step keeps index zero yet adds no row and does not count toward node 0, since `has_timing_row()` is false for it. |
| `Small_CompiledGraph.ASharedIndexKeepsItsMultiplicity` | Several nodes sharing one index make one row that counts them. |
| `Small_CompiledGraph.CarriesTheCostOfTheFirstNode` | The first node of an index names the row and states its cost. |
| `Small_CompiledGraph.AnIndexNoNodeRegisteredUnderHasNoRow` | An index no node registered under has no row. |
| `Small_CompiledGraph.TheSentinelIsNotARow` | The sentinel node is not a row of the table. |
| `Small_CompiledGraph.ANodeWithNoDeviceWorkIsHostNative` | A node with no device work is marked host-native and a kernel node is not. |
| `Small_CompiledGraph.AnEmptyPlanBuildsAnEmptyTable` | An empty plan builds an empty table rather than none. |
| `Small_CompiledGraph.ACaptureAfterTheFirstLeavesTheEarlierTableIntact` | A second capture builds a fresh table and leaves the one a run still holds intact. |
