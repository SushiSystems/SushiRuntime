# report

The module holds what a run reports about itself: the `RunReport` a run verb returns and the
records it carries. It is header-only, and its headers are installed.

It depends on the C++ standard library, on `core`, for `OperationID` and `NodeCost`, and on `handle`, for `DeviceKey`.

## Public entry points

| Header | Holds |
| --- | --- |
| `run_report.hpp` | `RunReport`, `ExecutionLayer`, `NUMANodeStatistics` and `DistributedStatistics` |
| `replay_statistics.hpp` | `ReplayStatistics`, the recording a replayed run submitted, and `RecordedLayout`, how it lays the plan out |
| `layer_steps.hpp` | `LayerSteps`, how many steps of a run each layer ran |
| `node_event_record.hpp` | `NodeEventRecord` and `K_HOST_DEVICE_INDEX` |
| `clock_pairing.hpp` | `ClockPairing` and `DeviceClock`, which place a device's event clock on the steady clock |
| `node_table.hpp` | `NodeTable` and `NodeTableRow`, the names, operations and costs of a plan's nodes by registration index |
| `drop_counts.hpp` | `DropCause` and `DropCounts`, how many dispatches a run left out of its timing |
| `transfer_observer.hpp` | `TransferObserver`, the interface that hears which path each copy took, and `TransferRecord`, what it hears; `AdvancedControls::install_transfer_observer()` takes one, so both are public |
| `run_observer.hpp` | `RunObserver`, the interface that receives a run's timing, `RunObservation`, what it receives, and `RunObserverHandle`, which removes an observer |
| `partition_report.hpp` | `PartitionReport` and `PartitionDeviceRow`, what a partition gave each device |
| `dispatch_width.hpp` | `K_WIDTH_UNKNOWN`, the marker of a dispatch with no element count |

Every name is declared in `SushiRuntime`. The engine fills these types and a consumer reads them,
so the module sits in the foundation tier, below both.

## run_report.hpp

`RunReport` holds the outcome of a run: success, cancellation, the task count, the execution layer,
whether a submit funnel submitted any of its kernel nodes (`funnelled`), the NUMA and distributed
counts. `ExecutionLayer::Host` names a run a graph's run placement policy sent to the calling
thread, which submitted no device work. It holds no timing. A run's timing leaves the runtime through a
`RunObserver`, and the profiler's zones, values and counters carry the rest.

### replay

`RunReport::replay` is the `ReplayStatistics` of the recording a replayed run submitted: its layout,
lanes and edges, the idle kernels at its ends, the steps one launch runs, the step time the cost
model predicts and the median one the lane race measured. The prediction is the price of one step a
launch, so it is too high for a launch that runs several. A run on another layer leaves
`RecordedLayout::None` and zeros. A time of zero says that nothing was predicted or that no race was
decided. `name_of()` gives a layout the name a log line or a CSV column carries. A `RunBatch` leaves
the defaults, since each of its graphs has a recording of its own.

### layer_steps

`RunReport::layer_steps` counts the steps the scheduler, the chain, the replay and the host ran. A run
of one graph has one count that is not zero, that of `layer`. A `RunBatch` may replay some graphs and
chain others; `layer` then names the chain, and the counts say how many steps were replayed. A
cancelled batch counts the steps that started.

### reset

reset() is what makes a report reusable. Assigning a fresh RunReport over an old one would free
every vector's storage and the next run would allocate it again; clearing keeps the buffers, so a
report handed to `run(RunReport&)` every tick stops allocating after the first run.

## run_observer.hpp

A runtime keeps any number of `RunObserver`s, added with `Runtime::add_run_observer()`. Every run of a runtime is
timed while it has at least one, chosen per run when the run is armed. `on_run()` receives one `RunObservation` for every run that finished
without a fault while the observer is added, on the thread that learned the run finished: the thread that
ended a blocking run, or the worker that reaped the last node of an asynchronous step. A run that was already armed
when the observer was added reports with no records, and no plan is rebuilt. `on_run()` must not throw, start a run, or add or remove an
observer.

`RunObserverHandle` is move-only and removes the observer it stands for when it is destroyed or `reset()`. It
holds the runtime weakly, so a handle that outlives its runtime removes nothing.

### RunObservation

| Member | Meaning |
| --- | --- |
| `layer` | Path that ran the run's steps |
| `table` | The plan's `NodeTable`, shared by every run of the plan |
| `events` | One `NodeEventRecord` per dispatch |
| `device_clocks` | One `ClockPairing` per device that ran a kernel or a task body of the run |
| `drops` | The `DropCounts` of the run |
| `graph_id` | The id of the graph that owns the run's plan; 0 when none is known |

The observation is valid for the duration of `on_run()`; an observer that keeps a part copies it.

### NodeEventRecord

There is one NodeEventRecord per node dispatch, never one per SYCL command group a host-work node
submits internally; a body that submits several kernels hands each event over, and the record then spans them
all. `invocation` is the step index within `run(steps)`, zero for a single run.
`node_index` is the node's public registration index, so several internal nodes one `add()` call
created share it and the pair may repeat within a run. `device_index` names the device whose queue
ran the dispatch, or `K_HOST_DEVICE_INDEX` for a node that ran on a worker thread with no queue.
`submit_thread` is the profiler's index of the submitting thread, 0 when unknown. `submit_ns` is a
steady reading on every record, taken before the host began to submit the dispatch. The `start_ns`
and `end_ns` of a device record are on that device's event clock, which its `DeviceClock` pairs with
the steady clock; a host record's are on the steady clock. The record is 48 bytes and its first seven fields keep their order,
since SushiEngine mirrors the layout.

### NodeTable

One row per registration index: name, `origin` (the caller's own operation the node belongs to, empty when
none), operation, optional `NodeCost`, whether the node is host-native and how many internal nodes share the
index. The table also holds the `label` the graph had when the plan was built and the graph's `graph_id()`,
so spans of two graphs of one runtime can be told apart. The name and the operation are the first node's of that index. A plan
builds the table once and every observation of its runs shares it.

### DropCounts

A dispatch that leaves no record is counted under one cause: an unreadable event, a full ledger row, a node
past the table, a kernel with no event, or no device queue. `first_node` is the registration index of the first
one lost. A run that lost none has all counts zero.

## clock_pairing.hpp

### ClockPairing

A `ClockPairing` places one event reading of a device, `event_ns`, at `steady_ns` on the steady clock,
and a reading t converts to `steady_ns + (t - event_ns)`. The true steady time of any converted reading
lies within `uncertainty_ns` of it. The runtime fills it from the start and end of the run's
dispatches against the host's submit and reap readings, as
[the observability README](../../platform/observability/README.md#clock-pairings) says.

## partition_report.hpp

### PartitionReport

`PartitionReport` holds one `PartitionDeviceRow` per device in `DeviceKey` order, the modelled and
measured step time of the plan, the floor's modelled step time and devices, and the floor flag. A row
names the device and its pool, the nodes assigned to it, the bytes of the buffers homed on it, the
modelled time of its nodes, its measured time per step, a `PartitionCopyRow` per path its copies took
and, for a refused job, the bytes its pool lacked. A device that received no node has a row of zeros. `to_text()` writes one
header line and one line per device, for a log. The partitioning module fills it
(`modules/engine/partitioning/README.md`, "PartitionReportBuilder") and `Runtime::partition_report()`
returns it.

## Tests

`tests/foundation/report/` builds `sr_report_test_objects`, linked into `sr_foundation_tests`.

## recording_observer.hpp

`SushiRuntime::RecordingObserver` is a header-only `RunObserver` that copies every
`RunObservation` it receives under a mutex, since `on_run()` runs on the thread that learned the
run finished. `count()`, `runs()` and `last()` read the copies and `clear()` forgets them. A test
adds it with `Runtime::add_run_observer()` and keeps the returned handle while it reads runs.

## Designs

<!-- designs:begin -->
- [PROFILING](../../../docs/design/PROFILING/README.md): How SushiRuntime reports its own time to SushiProfiler and to any observer, and which timing leaves its public report.
<!-- designs:end -->
