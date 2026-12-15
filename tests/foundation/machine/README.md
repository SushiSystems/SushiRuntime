# machine tests

The tests of the `machine` module, mirroring `modules/foundation/machine/`.
`tests/foundation/machine/CMakeLists.txt` builds them into `sr_machine_test_objects`, linked into `sr_foundation_tests`. `sr test` runs them
with the rest; `sr run sr_foundation_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_device_filter.cpp

The file tests `admits_class()` and `admits()`, which decide on values which devices a
`DeviceFilter` accepts. That a default runtime drives a device of every class the machine has is
tested through `Runtime` in `tests/surface/api/runtime/test_runtime_config.cpp`
(`Medium_DefaultDeviceFilter`).

| Test | What it proves |
| --- | --- |
| `Small_DeviceFilterClass.TheDefaultFilterAcceptsTheClass` | Rows of the four classes: the default filter accepts each, with or without fp64. |
| `Small_DeviceFilterClass.AFilterThatAdmitsNoClassAcceptsOnlyAnUnlistedClass` | Rows of the four classes: a filter with every listed class off accepts only `DeviceKind::Other`. |
| `Small_DeviceFilter.TurningOneClassOffDropsThatClassAlone` | A filter with the GPU class off drops a GPU and keeps a CPU and an accelerator. |
| `Small_DeviceFilter.RequireFp64DropsADeviceWithoutIt` | With `require_fp64` set, a device without fp64 is dropped and one with it is kept. |

## test_node_facts.cpp

The file tests NodeFacts: a copy keeps the labels in order and every device.

| Test | What it proves |
| --- | --- |
| `ACopyKeepsTheLabelsInOrderAndTheDevices` | Checks that a copy keeps the label order and each device. |

## test_node_label.cpp

The file tests NodeLabel: a key and a value that copy as plain strings.

| Test | What it proves |
| --- | --- |
| `ACopyKeepsTheKeyAndTheValue` | Checks that a copy keeps both strings. |

## compile_device_description.cpp

Includes `device_description.hpp` alone, so the build fails if the header misses an include. It holds no test.

## compile_device_facts.cpp

Includes `device_facts.hpp` alone, so the build fails if the header misses an include. It holds no test.

## compile_device_kind.cpp

Includes `device_kind.hpp` alone, so the build fails if the header misses an include, and states at file scope that `DeviceKind` is stored in one byte. It holds no test.

## compile_operating_system.cpp

Includes `operating_system.hpp` alone, so the build fails if the header misses an include, and states at file scope that `OperatingSystem` is stored in one byte. It holds no test.

## compile_pin_policy.cpp

Includes `pin_policy.hpp` alone, so the build fails if the header misses an include, and states at file scope that `PinPolicy` is stored in one byte. It holds no test.

## compile_replay_lanes.cpp

Includes `replay_lanes.hpp` alone, so the build fails if the header misses an include, and states at file scope that `ReplayLanes` is stored in one byte. It holds no test.

## compile_worker_pool.cpp

Includes `worker_pool.hpp` alone, so the build fails if the header misses an include. It holds no test.

## compile_band_map.cpp, compile_bounded_band_map.cpp, compile_byte_runs.cpp, compile_checked_count.cpp, compile_cost_term.cpp, compile_operand_map.cpp, compile_panel_map.cpp, compile_part_kernels.cpp, compile_split_join.cpp, compile_whole_map.cpp and compile_windowed_band_map.cpp

Each includes its header alone, so the build fails if the header misses an include. They hold no test;
`test_range_map.cpp`, `test_part_cost.cpp`, `test_node_split.cpp` and `test_local_part_kernels.cpp` test
what the headers declare.

## test_node_split.cpp

NodeSplit, how a node states as data that it may run in parts.

| Test | What it proves |
| --- | --- |
| `Small_NodeSplit.ADefaultSplitStatesNothingButAGrainOfOne` | A default split names axis zero, no extent, no operand, no operation, no parameter, grain 1, no stated cost and no join. |
| `Small_NodeSplit.TwoEqualSplitsCompareEqual` | Two splits built alike, every field set, compare equal. |
| `Small_NodeSplit.ASplitThatDiffersInAnyOneFieldIsNotEqual` | Row by row, a change to one field (axis, extent, reads, writes, operation, parameters, grain, cost, join kind, join fold) makes the split unequal. |

## test_range_map.cpp

RangeMap and its forms, checked against runs worked out by hand.

| Test | What it proves |
| --- | --- |
| `Small_RangeMap.EachFormGivesAPartTheBytesWorkedOutByHand` | For `WholeMap`, `BandMap`, `WindowedBandMap`, `PanelMap` and `BoundedBandMap`, the first, last and grain-aligned middle parts get the runs of the row table; the bounded band's last part stops at its end. |
| `Small_RangeMap.EveryFormGivesAnEmptyPartNoRuns` | Each of the five forms gives an empty part, and a part of units with no byte or past a bounded band's end, `ByteRuns{}`. |
| `Small_RangeMap.TheBandsOfACutMeetEndToEnd` | Two parts of a band cover its bytes once, the second starting where the first ends. |
| `Small_RangeMap.AWindowedBandHoldsOnlyTheWindowOfEachUnit` | The runs of a windowed band step by the pitch and hold the window only. |
| `Small_RangeMap.MapsOfDifferentFormsAreNotEqual` | Two forms with the same integers differ, and equality compares the integers. |
| `Small_OperandMap.EqualityComparesTheOperandAndTheMap` | Operand maps differ when the operand or the map differs. |

## test_link_bandwidth.cpp

`weighted_bandwidth()` takes the first transfer whole, moves a quarter of the way after, and ignores a
transfer of no bytes or no time. Small.

## test_part_cost.cpp

CostTerm and PartCost, priced exactly in integers.

| Test | What it proves |
| --- | --- |
| `Small_CostTerm.TheSlopeTermSumsTheUnitIndices` | The slope term of a part is the slope times the sum of its indices. |
| `Small_CostTerm.AnEmptyPartCountsNothing` | An empty part costs 0, fixed term included. |
| `Small_PartCost.APartitionSumsToTheWhole` | The parts of a cut sum to the cost of the whole axis: 710 operations and 510 bytes. |
| `Small_PartCost.TheFixedTermIsPaidOncePerPart` | Each part pays the fixed term once. |
| `Small_PartCost.EqualityComparesEveryTerm` | Changing either term makes two costs unequal. |

## test_local_part_kernels.cpp

LocalPartKernels on a CPU queue; each test skips without a CPU device.

| Test | What it proves |
| --- | --- |
| `Small_LocalPartKernels.SubmitHandsTheKernelThePartAndTheParameters` | `submit()` passes the registered kernel the part and the parameters. |
| `Small_LocalPartKernels.AnOperationWithNoKernelIsRefused` | An operation with no kernel gets `InvalidArgument`, and `has()` answers false. |

## test_part_executor.cpp

`PartPlace`, the place one part of a split node runs: a place on this machine or a worker's device.

| Test | What it proves |
| --- | --- |
| `Small_PartExecutor.AWorkerDeviceIsNeverALocalQueueOfTheSameNumber` | `LocalQueue{1}` and worker 1's device are unequal, and each answers only its own accessor. |
| `Small_PartExecutor.TheSameDeviceKeyOnTwoWorkersNamesTwoExecutors` | One device key on workers 1 and 2 names two executors, and neither equals the local device of that key. |

## test_split_part.cpp

SplitPart, the range and slice-order place of one part of a split node.

| Test | What it proves |
| --- | --- |
| `Small_SplitPart.EqualityComparesEveryField` | Equality of a part compares every field. |
