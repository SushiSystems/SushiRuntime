# harness tests

## test_benchmark_driver.cpp

The file tests `run_benchmark()` over a fake catalog whose runners complete at once.

| Test | What it proves |
| --- | --- |
| `ARefusedCommandLineExitsTwo` | An option the parser refuses exits 2 before any runner is made. |
| `EveryVerifiedRowExitsZero` | A run whose every output matches its oracle exits 0. |
| `AnUnverifiedRowExitsOne` | One output that differs makes the run exit 1. |
| `APathFilterMeasuresThatPathAlone` | `--path` makes the runner of the named path and no other. |
| `ListingTheRowsMeasuresNone` | `--list-rows` exits 0 and makes no runner. |
| `ARowCarriesTheRecordingItsRunnerReplayed` | The layout and the lanes a runner's `recording()` names are in the row. |
| `ARunnerThatTimesItselfGivesTheRowItsOwnTime` | A runner whose `timed_micros()` answers gives the row that time, divided by the workload's divisor, in place of the driver's clock. |

## test_call_shape.cpp, test_memory_kind.cpp, test_rebuild_variant.cpp

Each file checks the names its enumeration has on the command line and in the result file.
`test_rebuild_variant.cpp` also checks that an update and a handed chain add another value every
iteration and a reuse the same one.

## test_csv_report.cpp

The file tests the result file in the test's temporary folder.

| Test | What it proves |
| --- | --- |
| `ANewFileStartsWithItsVersionAndColumns` | A new file opens with `# format_version: 4`, the machine facts with the driver model, and the column line. |
| `AReplayRowHasOneFieldPerColumn` | A row that asks for a layout and a launch budget has as many fields as the column line, with both in them. |
| `EachRowNamesTheBuildAndTheSyclRuntimeOfItsProgram` | Two programs appending to one file each write their own build type and SYCL runtime into their rows. |
| `TheMachineIsReadForTheFirstRowAlone` | The machine's facts are read once, for the row that starts the file. |
| `ASecondRowIsAppendedWithoutASecondHeader` | A second row adds one line. |
| `ACommaInANoteBecomesASpace` | A comma in a text field is written as a space, so a row keeps its columns. |

## test_machine_facts.cpp

The file reads the machine the tests run on: a named operating system, a positive count of
logical processors, a processor name without trailing spaces, and a driver model.

## test_recording_facts.cpp, test_replay_choice.cpp

The first checks that a row which replayed nothing names no layout. The second checks that every
layout of the ablation, and any lane count, is parsed back from its name, that a name with no lane
count is refused, and that `all` gives a workload one node wide the runtime's own layout alone.

## test_row_arguments.cpp

The file checks that the options `row_arguments()` writes for a W4 reuse row parse back to that
row's workload, size, steps, path, shape, variant, memory and counts, and those of a replay row to
its layout and launch nodes.

## test_row_plan.cpp

The file tests `plan_rows()`: a rebuild row per variant in the each shape, none for a path with no
variant, both shapes for every other workload, every path of one size before the next size, and
the variant column.

## test_run_options.cpp

The file tests the command line: its defaults, `--workload`, the refusals, a zero warm-up count,
`--size` and `--steps` over the default sizes, `--variant`, and the `all` filter.

## test_runner_case.cpp, test_workload_runner.cpp

The first checks that a case builds a runner of its own on each call. The second checks that a
runner held through its interface is destroyed whole.

## test_sample_statistics.cpp

The file tests `summarize()`: the percentiles of five samples interpolated between ranks, the
median of an even count, and a count of zero for no sample.

## test_sleep_probe.cpp

Medium, because it sleeps on the machine's timer: the median of three 100 us sleeps lasts at least
100 us.

## test_workload.cpp, test_workload_oracles.cpp

The first checks the workload table: names, the chain's four sizes, default shapes of each
workload's own, that the rebuild workload alone rebuilds every iteration, which workloads run nodes
side by side, and the time units. The
second checks each oracle against a sum done by hand.

## test_workload_table.cpp

The file checks that `row_of()` finds the first, a middle and the last row of a table by workload.
