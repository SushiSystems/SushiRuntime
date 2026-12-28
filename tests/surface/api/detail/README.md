# api tests: detail

The tests of the callable traits, the node emitters and the fault record of `api/detail/`. They are part of `sr_surface_tests`;
[the page of the module's tests](../README.md) says how to run them.

A test here that runs a described node allocates its data through `Runtime::buffer`. When the
description has a host form (`NodeDescription::host_form`), the test calls it on a host runtime from
`TestSupport::HostRuntimeTest` and runs small. A description with no host form (a raw command group,
a queue body) takes the program's runtime from
`TestSupport::RuntimeTest` and runs medium. A test that builds a description and reads its fields
touches no device and runs small. Headers whose tests were removed are compiled alone by the
`compile_*.cpp` files below.

## description_runner.hpp

`run_description()` runs the work of a described node once on the runtime's first queue and waits:
a command group is submitted, queue work is called with no dependency, and host work is called on
the test's thread. `queue_of()` returns that queue through `Runtime::advanced()`.
`bound_controls(dynamic, capacity, fault)` builds the late controls of a `Dynamic` with
`make_late_bindings()`, registers its providers on a `StepMachinery` and runs the machinery's
`before_step()`, so the controls hold the count and the base the providers returned and `fault` holds
what the step's check of them wrote. With no capacity given, every window fits. The emitter tests use
them, so they need no graph and no plan.

## compile_late_controls.cpp, compile_node_description.cpp, compile_node_spec.cpp, compile_plan.cpp, compile_recorded_nodes.cpp, compile_step_machinery.cpp

Each file includes one header of `api/detail/` and nothing else, so the header carries every include
it needs. The headers declare an opaque name held by pointer, defaults, a value holder, an interface
or a class whose promises are shown by the graph tests (`graph/test_run_batch/` for a batch,
`graph/test_plan_view.cpp` for the node table, `vocabulary/test_dynamic.cpp` for a window past the
capacity, `data/test_state.cpp` for a State that moves).

## test_bound_pointers.cpp

The file tests `bound_pointers()` through a captured description's host form, run inside a
`KernelPointerScope` the way `Node::execute()` opens one.

| Test | What it proves |
| --- | --- |
| `WithNoBoundTableTheRecordedPointersAreKept` | With no scope open, the recorded pointers are handed on. |
| `ANodeOnDeviceOneReadsTheCopiedInstance` | A node bound on device 1 reads the copy there, not the stale home instance on device 0. |
| `ANodeOnTheHomeDeviceReadsTheHomeInstances` | A node bound on the home device reads the home instances and counts a home bind only. |

## test_assertion_logging.cpp

The file tests `install_fatal_logging()`. Each test runs a failing `SR_VERIFY` in a child process
after the installation and reads the child's standard error, so all three are medium death tests.

| Test | What it proves |
| --- | --- |
| `LogsTheFailedCheckAtFatal` | A `[FATAL]` record carries the condition and the message. |
| `TheDefaultHandlerStillWritesItsLineAfterTheLog` | The handler that was installed before still writes its line. |
| `ASecondInstallationLogsTheFailedCheckOnce` | After two installations the child's standard error holds `[FATAL]` once; a second handler chained to the first would write it twice. |

## test_before_step_hooks.cpp

The file tests `BeforeStepHooks`. It touches no device, so both tests are small.

| Test | What it proves |
| --- | --- |
| `HooksRunInOrderWithTheCount` | Every hook runs once per call, in the order added, with the count; the second hook captures 256 bytes. |
| `AMovedObjectKeepsItsHooks` | A moved `BeforeStepHooks` runs the hooks it was handed. |

## test_callable_checks.cpp

The file tests the kernel traits: which callable each launch form takes.

| Test | What it proves |
| --- | --- |
| `EachLaunchTakesItsIndex` | `is_launch_kernel_v` is true for a kernel that takes the index its launch passes (a count, an `Extent<2>` and an `NdRange<1>`) and false for a count launch given an `id` kernel; `accepts_kernel` agrees. |

## test_callable_traits.cpp

The file covers the callable traits of `detail/callable_traits.hpp` and `is_launch_kernel_v` of
`detail/callable_checks.hpp`. No case runs a graph: each reads a trait for a lambda declared in
the test.

### `AMutablePerElementKernelIsRejected`, `AMutableRangeKernelIsRejected`

`is_per_element_v` and `is_range_kernel_v` are true for a lambda and false for the same lambda
declared `mutable` while it captures a counter. The emitters call both kernels as const objects, so
a trait that accepted the `mutable` one let it past the `static_assert` and failed inside the
emitter. A captureless `mutable` lambda is not covered here: it converts to a function pointer.

### `AMutableRawKernelIsAccepted`

`is_raw_kernel_v` is true for a `mutable` lambda: `raw_node()` stores the command group in a
`std::function`, which calls it as a non-const object.

### `ACoupledKernelMustTakeItsInputsAsConst`

`accepts_coupled_rule()` holds a `static_assert`, so the test reads the trait under it.
`is_launch_kernel_v` with a `const Word*` input is true for a kernel that declares the input
`const Word*` and false for one that declares it `Word*`, for a count and for an `Extent<1>`.

## test_device_fault.cpp

The file covers `Detail::record_device_fault()` for values past a uint32. Two `static_assert`s pin
`saturated_fault_word()` at compile time, and a third refuses to compile the file where
`std::size_t` is not wider than a uint32.

| Test | What it proves |
| --- | --- |
| `AFieldPastAUint32IsStoredSaturated` | A record written with a base and a capacity of `UINT32_MAX + 5` holds `UINT32_MAX` in both words and the count as given. |
| `TakingASaturatedRecordNamesItsStartAndClearsIt` | `take_device_fault()` returns an `InvalidGraph` error that names `4294967295` as the start of the window, clears the record, and returns nothing when asked again. |

## test_device_pass.cpp

The file covers `Detail::compiled_for_device_v`.

### `MatchesWhetherTheBuildCompilesTheUnitWithFsycl`

The expected value is `K_UNIT_COMPILED_WITH_FSYCL`, which the build states through
`SR_TEST_UNIT_COMPILED_WITH_FSYCL` in `tests/surface/api/CMakeLists.txt`. On a toolchain that works per
source the units in `DEVICE_SOURCES` get `-fsycl` and this file is not one of them, so the value is `0`;
on any other the whole target takes the device pass and it is `1`.

## test_dropped_outcome.cpp

The file tests `log_dropped_outcome`: the WARN a step nobody waited for leaves when it failed.

| Test | What it proves |
| --- | --- |
| `LogsTheErrorAndWhereItWasDropped` | The line names the error, its message and the call that dropped it. |

## test_emit_captured.cpp

The file tests `captured_node()`: the kernel receives one pointer per capture.

| Test | What it proves |
| --- | --- |
| `TheKernelReceivesEachPointer` | The kernel reads one capture and writes the other at each index, and the description states the width, the handles and the home addresses, and marks itself `rebindable`. |

## test_emit_device_sized.cpp

The file tests `device_sized_node()`: the launch covers the capacity and stops at the live width.

| Test | What it proves |
| --- | --- |
| `Small_EmitDeviceSized.OnlyTheLiveIndicesRun` | The host form runs only the indices below the live width; the rest keep their value. |

## test_emit_dynamic.cpp

The file tests `dynamic_node()`: a late-bound description runs over the live window it is given. The
controls come from `bound_controls(sized(...))`. It also tests `with_device_slots()` and the slot
addresses `read_late_window()` reads from a bound table.

| Test | What it proves |
| --- | --- |
| `TheKernelRunsOverTheLiveCount` | The kernel runs over the live count only, and the description keeps the controls it was given. |
| `DeviceSlotsJoinThePointerTableCountFirst` | `with_device_slots()` appends the count slot's buffer and address, then the base slot's, and leaves the description not `rebindable`. |
| `AWindowWithNoDeviceSlotAddsNoPointer` | A Dynamic with only a host count adds nothing to the pointer table. |
| `TheWindowReadsTheSlotTheNodeBound` | Inside a `KernelPointerScope` bound on device 1, `read_late_window()` gives the count slot at the instance the table bound, not the recorded address. |

## test_emit_host.cpp

The file tests `host_node()`: a host description that runs its function on the calling thread. It
touches no device, so both tests are small.

| Test | What it proves |
| --- | --- |
| `AHostNodeDescribesItsKindWidthAndWrites` | The description is a host node with the width and the written region it was given and holds worker work. |
| `AHostNodeRunsItsFunctionOnce` | Its work calls the function once. |

## test_emit_late_count_resolver.cpp

The file tests `late_count_resolver_node()`, whose fill receives each count's live value, and
`resolver_submit_form()`, which says whether a replay may record the resolver.

| Test | What it proves |
| --- | --- |
| `Small_EmitLateCountResolver.TheFillReceivesTheLiveCounts` | A fixed and a host count reach the fill as their live values through the host form. |
| `Small_LateCountResolverForm.AHostProviderKeepsTheResolverOutOfARecording` | One count from a host provider makes the resolver `StepBound`, so its provider is asked at every step. |
| `Small_LateCountResolverForm.FixedCountsLetTheResolverBeRecorded` | A resolver of fixed counts alone is `Fixed`. |

## test_emit_launch.cpp

The file covers the reach `detail/emit_launch.hpp` computes for a launch whose origin plus size may
not fit a `std::size_t`, and the refusal made from it.

| Test | What it proves |
| --- | --- |
| `Small_LaunchReach.ReachIsOriginPlusSizeWhenItFits` | An `Extent<1>` of 8 elements at origin 16 reaches 24. |
| `Small_LaunchReach.ReachSaturatesAtTheLargestSizeWhenTheSumWraps` | The same extent and an `NdRange<1>` at origin `SIZE_MAX - 3` reach `SIZE_MAX`, and `saturated_reach(SIZE_MAX - 7, 8)` is `SIZE_MAX`. |
| `Small_LaunchReach.ALaunchPastItsHandleIsRefused` | `launch_refusal()` returns an `InvalidGraph` error for a wrapping extent over a handle of 8 elements. |
| `Small_LaunchReach.ALaunchInsideItsHandleIsNotRefused` | It returns nothing for an extent that fits. |
| `Small_LaunchIndex.ShiftedIdAddsTheOriginToEachDimension` | `shifted_id()`, the index math of the device launch, adds the origin to the id in each dimension. |
| `Small_LaunchIndex.ShiftedIdWithAZeroOriginIsTheDeviceId` | A zero origin leaves the id unchanged. |
| `Small_LaunchReachRecord.ARefusedLaunchRecordsNoRule` | `add_rule(extent, state, kernel)` with a wrapping extent keeps a refusal and records no rule. A wrapped sum would be 4, which is inside the State. |

## test_emit_state.cpp

The file covers the nodes `detail/emit_state.hpp` and `detail/emit_dynamic.hpp` build for State
and coupled rules. `seeded_state` fills the current field with the index plus `K_SEED` and the next
field with `K_CANARY`, so an element a kernel did not write is recognisable. The cases that build a
description outside a recorder call its `host_form` and read the next field, since no
advance is registered.

| Test | What it proves |
| --- | --- |
| `ACoupledRuleReadsItsInputsThroughConstPointers` | `add_coupled(Coupled(out, left, right), kernel)` with a kernel that takes both inputs as `const Word*` writes `current + a * b` into `out` and leaves both inputs as they were. |
| `StateCoupledAndUntrackedNodesReportTheirLaunchWidth` | A profiled graph holds a State rule, a coupled rule with a count and an untracked launch. Their node events report the State's size and the two counts as `launched_width`, compared sorted because the nodes share no region. |
| `AStateNodeBuiltFromItsViewRunsTheRule` | `state_launch_node()` over the State's view writes `current + 1` into the first `K_PREFIX` words of the next field and leaves the rest at `K_CANARY`. |
| `ACoupledNodeBuiltFromItsViewsRunsTheRule` | `coupled_launch_node()` writes `current + 2 * other` into the next field. |
| `ADynamicStateNodeBuiltFromItsViewRunsTheLiveWindow` | `dynamic_state_node()` with controls that bind a count of `K_PREFIX` increments those words and keeps `K_CANARY` past them. |

## test_emit_task.cpp

The file tests `task_node()` and `operand_task_node()`: task descriptions whose work receives the queue.

| Test | What it proves |
| --- | --- |
| `Small_EmitTask.ATaskNodeDescribesItsKindWriteAndWork` | The description is a task node with the written region it was given and holds queue work. |
| `Small_EmitTask.ATaskBoundByHandleIsRebindableWithItsHandlesInOrder` | `operand_task_node()` keeps the handles in the order given, leaves `pointer_homes` empty for the directory, and marks the description `rebindable`. |
| `Small_EmitTask.ATaskWithoutHandlesStaysFixedToHome` | `task_node()` names no handle and leaves the description not `rebindable`. |
| `Medium_EmitTask.ATaskNodeRunsOnTheQueue` | Its work runs on the queue it is handed and stores its value. |

## test_emit_tracked.cpp

The file tests `launch_node()`, `range_node()`, `raw_node()` and `operand_raw_node()`: the width each
states and the work each runs. The description tests and the launch run test are small; the range and raw run tests use the program's runtime.

| Test | What it proves |
| --- | --- |
| `Small_EmitTracked.ALaunchNodeStatesItsKindAndWidth` | A launch is a kernel node of the width it was given. |
| `Small_EmitTrackedRun.ALaunchRunsOncePerIndex` | A launch over a count runs the kernel once per index. |
| `Small_EmitTracked.ARangeNodeStatesItsWidth` | A range description states the width it was given. |
| `Medium_EmitTracked.ARangeKernelGetsTheWholeRange` | A range kernel is handed the whole range and the handler. |
| `Small_EmitTracked.ARawNodeKeepsTheStatedWidth` | A raw command group keeps the width the caller states. |
| `Small_EmitTracked.ARawNodeBoundByHandleIsRebindableWithItsHandlesInOrder` | `operand_raw_node()` is a kernel node of the `Fixed` form that keeps the handles in the order given, leaves `pointer_homes` empty for the directory, and is `rebindable`. |
| `Small_EmitTracked.ARawNodeBoundToNoHandleStaysFixedToHome` | With no handle the description is not `rebindable`. |
| `Medium_EmitTracked.ARawNodeRunsItsCommandGroup` | The command group of a raw description runs. |

## test_emit_untracked.cpp

The file tests the untracked emitters: no regions, the device stated, and the work run.

| Test | What it proves |
| --- | --- |
| `Small_EmitUntrackedRun.AnUntrackedLaunchNamesItsDevice` | An untracked launch names its device, touches no region and runs its kernel. |
| `Small_EmitUntracked.ARangeFormStatesItsWidthAndDevice` | The range form states the width and the device it was given. |
| `Small_EmitUntracked.ARawFormIsUntrackedOnItsDevice` | The raw form is untracked and states the device it was given. |

## test_graph_id.cpp

`GraphId`, the process-wide identity of one owner of plans.

| Test | What it proves |
| --- | --- |
| `Small_GraphId.IdsAreNonZeroAndDistinct` | Two identities are non-zero and differ. |
| `Small_GraphId.AMovedFromIdReportsZero` | A moved-from identity reports 0 and the moved-to one keeps the value. |
| `Small_GraphId.MoveAssignmentHandsTheIdentityOver` | Move assignment hands the identity over and leaves the source with none. |
| `Medium_GraphId.SeveralThreadsNeverTakeTheSameId` | The counter never repeats an id when four threads take 500 each at once. |

## test_handle_access.cpp

`HandleAccess`: the keys and the liveness of a Buffer and a State. The handles adopt made-up
addresses through `tests/support/adopted_handles.hpp`, so no case touches a device.

| Test | What it proves |
| --- | --- |
| `ABufferKeyIsItsHandle` | A buffer's key is its handle. |
| `ABufferLivenessEndsWithIt` | A buffer's liveness observer expires when the buffer is destroyed. |
| `AStateReadsCurrentAndWritesNext` | A state's read key is its current field and its write key its next one. |

## test_dotted_name.cpp

The file tests `Detail::is_dotted_name()` on values. The death test of `test_placement_scope.cpp` keeps the
wiring: that a name it refuses stops `Runtime::placement_scope()`.

| Test | What it proves |
| --- | --- |
| `ANameWithNonEmptySegmentsIsValid` | A plain name, a dotted name and a three-segment name pass. |
| `AnEmptyNameIsInvalid`, `ANameThatStartsOrEndsWithADotIsInvalid`, `ANameWithTwoDotsInARowIsInvalid` | An empty name, a leading or trailing `.` and a `..` fail. |

## test_local_rule_device.cpp

The file tests `local_device_under()`, `absent_refusal()` and `resolve_scope_device()` over a hand-made
`NodeFacts` and a rule set, with no runtime.

| Test | What it proves |
| --- | --- |
| `ADevicePastTheMachineGivesNoneUnderLocalAndWait`, `ADeviceTheMachineHasIsGivenWhateverTheAbsentAction` | A device the machine lacks gives none under `Local` and `Wait`; one it has is given under every action. |
| `ADevicePastTheMachineIsRefusedUnderFailNamingTheRuleAndTheDevice` | `Fail` returns `InvalidArgument` whose text holds the caller, the rule's name, what is placed, the device index, the machine name and its device count. |
| `AScopeOfNoMatchingRuleResolvesToDeviceZero`, `AScopeResolvesToTheDeviceItsRuleNames`, `AScopeOfAnAbsentDeviceResolvesToDeviceZeroUnderLocalAndIsRefusedUnderFail` | `resolve_scope_device()` gives device 0 with no matching rule, the named device when present, device 0 under `Local` and the refusal under `Fail` when absent. |

## test_late_count_resolution.cpp

The file tests `late_count_source()` and `read_live_count()`: the host path, the slot read and the capacity bound.

| Test | What it proves |
| --- | --- |
| `HostCountsResolveOnTheHost` | A fixed count is its own live value, and a host count calls its provider. |
| `AHostCountAboveTheCapacityResolvesToZero` | A host count above the capacity is recorded as a fault and resolves to zero. |
| `ADeviceSlotIsReadWhereItStands`, `ASlotWordAboveTheCapacityResolvesToZero` | `read_live_count()` reads the word of a slot and faults to zero above the capacity, over a plain word. |

## test_late_window.cpp

The file tests `LateWindow`: where each control comes from, which windows fit, and the host's run of a
node.

| Test | What it proves |
| --- | --- |
| `AWindowFitsWhenItStartsAndEndsWithinTheCapacity` | Six windows over 8 elements: the whole capacity, up to its end and an empty one at its end fit; one element past the end, an empty one past the end and a count whose sum with the base wraps do not. |
| `AHostWindowIsTheCountAndTheBaseTheHostHolds` | With no slot and no words the window is the host's count and base. |
| `NoCountTakesTheRestOfTheCapacity` | A window with no count covers the rest of the capacity from the base. |
| `TheWordsOfARecordingReplaceTheHostValues` | A window with words takes its count and base from them. |
| `ADeviceSlotReplacesTheWordsAndTheHostValue` | A window with words and slots takes its count and base from the slots. |
| `OnlyTheEnabledWordOfARecordingTurnsTheNodeOff` | A window with no words is enabled; one with words is enabled as its first word says. |
| `AnUnboundWindowReadsAsTheRestOfTheCapacity` | Controls built from a `Dynamic` that states no count read as the rest of the capacity. |
| `ABoundWindowCarriesTheCountAndTheBaseItWasGiven` | Controls built from `sized(4).based_at(1)` read a count of 4 and a base of 1. |
| `AHostRunVisitsEachElementOfTheWindow` | The host form of a window of 3 from 2 calls the kernel with 2, 3 and 4. |
| `AHostRunOfAWindowThatDoesNotFitVisitsNothing` | The host form of a window of 3 from 6 over 8 elements calls the kernel with none. |

## test_node_stamp.cpp

The file tests the parameter limit of a node, shown through `Graph::add`: `Small_NodeParameterLimit`
runs one row at `NodeOptions::K_MAX_PARAMETERS` parameters and one row past it, and the copy of the
parameters into a `Detail::NodeStamp`, which the stamp's constructor makes.

| Row | What it proves |
| --- | --- |
| `AtTheLimit` | The add is accepted and the graph holds one node. |
| `OnePastTheLimit` | The add is refused and the graph holds no node. |
| `Small_NodeStamp.TheStampHoldsTheParametersOfTheOptionsInOrder` | The stamp holds the parameters of the options in order, their count, and 0 in the slot after the last. |
| `Small_NodeStamp.TheStampHoldsThePromiseToOrderAfterDependencies` | The stamp holds `orders_after_dependencies` of the options, and false when the options made no promise. |
| `Small_NodeStamp.TheStampHoldsThePromiseToSubmitFixedWork` | The stamp holds `submits_fixed_work` of the options, and false when the options made no promise. |
| `Small_NodeStamp.TheStampHoldsACopyAndNotTheCallersStorage` | A source that changes after the stamp is made does not reach the stamp. |
| `Small_NodeStamp.ParametersUpToTheLimitAllReachTheStamp` | `NodeOptions::K_MAX_PARAMETERS` parameters all reach the stamp. |
| `Small_NodeSplitRefusal.ASplitBreakingAnyOneRuleIsRefused` | `split_refusal()` answers `InvalidArgument`, row by row, for a split with no operation, no written operand, grain 0, a fold with no operation, or `K_MAX_SPLIT_PARAMETERS` + 1 parameters. |
| `Small_NodeSplitRefusal.ASplitWhoseBytesOrCostOverflowIsRefused` | `split_refusal()` answers `InvalidArgument` for a written band or a read panel whose bytes pass 2^64 over the extent, and for a linear or slope cost that does. |
| `Small_NodeSplitRefusal.ASplitKeepingEveryRuleIsAdmitted` | `split_refusal()` answers nothing for a split with a named operation, one written operand and grain 1. |
| `Small_NodeSplitRefusal.ASplitAtTheSplitParameterCapIsAdmitted` | `split_refusal()` answers nothing for a split of `K_MAX_SPLIT_PARAMETERS` parameters, four times a node's own cap. |

The copy of the operation, the placement, the determinism and the name into a node is read from the
plan in `graph/test_plan_view.cpp`, and the width in `graph/test_node_options.cpp`. The copy of the
parameters has no public reader and is in the backlog.

## test_step_machinery.cpp

The file tests the check a step's binding updater makes of a window the host states whole, before any
layer runs the step, and which steps ask a provider of the caller's. Every window is checked against
8 elements.

| Test | What it proves |
| --- | --- |
| `AHostWindowPastItsCapacityIsAFaultOfTheStep` | A window of 3 from 6 leaves a window fault that names 6, 3 and 8. |
| `AHostWindowThatFitsIsNoFault` | A window of 3 from 5 leaves no fault. |
| `AWindowOfADisabledNodeIsNoFault` | A window that does not fit, of a node the step turns off, leaves no fault. |
| `AWindowWithADeviceSlotIsLeftToItsKernel` | A window whose count lies in a device slot leaves no fault, whatever its host base. |
| `AWindowWithAProviderAsksTheCaller` | A window whose base and count come from providers asks the caller. |
| `ACountAsksItsProviderUnlessAValueIsGiven` | A `from_host()` count asks the caller, and not once a value is given for a copy of it; a value for another count changes nothing. |
| `AFixedCountAsksNobody` | A `fixed()` count asks nobody. |
| `AMachineryAsksTheProvidersOfTheOnesItDrives` | A machinery that drives another one asks for that one's count. |

## test_step_run.cpp

The file covers the run entries the calls of `step_run.hpp` serve, through `Graph`.

| Test | What it proves |
| --- | --- |
| `RunUntilStepsOncePerFalseAnswerOfItsStopTest` | `run_until` with a stop test that answers false twice runs a host node twice. |
| `AGraphRunsAfterAnotherGraphsRunHasReturned` | A second graph's run is accepted once the first graph's blocking run has returned. |
| `CancellingAGraphWithNoStepPendingChangesNothing` | `cancel()` on a graph with no step pending leaves its next run to run its node. |
