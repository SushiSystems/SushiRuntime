# machine

What a runtime is asked to run on and what it reports back about it: the device filter, the
pin policy and the replay lanes a caller sets, the device descriptions and the worker pool a runtime returns, and the
facts a machine states about itself. The
module is header-only and its headers are installed.

It depends on the C++ standard library, on `core` for `span`, `OperationID` and `Result`, and on
`handle` for the `BoundOperands` a part kernel receives. `device_description.hpp` includes the SYCL
headers for the `sycl::backend` a device description names, and `part_kernels.hpp` and
`local_part_kernels.hpp` for the `sycl::queue` a part kernel receives; the other headers, `node_split.hpp`
among them, include no SYCL header.

## Public entry points

| Header | Holds |
| --- | --- |
| `device_filter.hpp` | `DeviceFilter`, the device classes and features a runtime accepts, and `admits_class()` and `admits()`, which apply it to one device |
| `device_kind.hpp` | `DeviceKind`, the class of a compute device |
| `device_description.hpp` | `DeviceDescription`, the inventory record of one device |
| `pin_policy.hpp` | `PinPolicy`, the choice between bound and floating workers |
| `replay_lanes.hpp` | `ReplayLanes`, how a replayed plan lays its nodes out as concurrent lanes |
| `worker_pool.hpp` | `WorkerPool`, the worker pool as the scheduler built it |
| `operating_system.hpp` | `OperatingSystem`, the system a machine runs |
| `node_label.hpp` | `NodeLabel`, one `key`/`value` pair a machine reports |
| `device_facts.hpp` | `DeviceFacts`, a device's kind, name and memory in bytes |
| `node_split.hpp` | `NodeSplit`, how a node states as data that it may be cut along one axis |
| `range_map.hpp` | `RangeMap`, the bytes of one operand each part touches, as one of a closed set of forms |
| `whole_map.hpp`, `band_map.hpp`, `windowed_band_map.hpp`, `panel_map.hpp`, `bounded_band_map.hpp` | The forms of a `RangeMap` |
| `byte_runs.hpp` | `ByteRuns`, equal runs of bytes at a fixed stride, what a map gives a part |
| `checked_count.hpp` | `sum_fits()` and `product_fits()`, whether a sum or a product of two counts fits in 64 bits |
| `operand_map.hpp` | `OperandMap`, a `RangeMap` over one of the node's bound operands |
| `link_bandwidth.hpp` | `K_MEASUREMENT_WEIGHT` and `weighted_bandwidth()`: the smoothing every measured time and link bandwidth goes through; `WorkerDirectory` and `PartTimeBuckets` both read it |
| `cost_term.hpp`, `part_cost.hpp` | `CostTerm` and `PartCost`, the operations and bytes of one part, exact in integers |
| `split_join.hpp` | `JoinKind` and `SplitJoin`, how the parts of a split are joined |
| `part_kernels.hpp` | `PartKernels`, the seam that runs a registered operation over one part |
| `local_part_kernels.hpp` | `LocalPartKernels`, the in-process registry of part kernels |
| `part_executor.hpp` | `PartPlace`, where one part of a split node runs: a place on this machine (`LocalQueue` at dispatch, `LocalDevice` in a plan) or a `WorkerDevice` (worker connection id and device key). `PartExecutor` and `PlannedExecutor` name the two forms; a worker's device is a type of its own, never an index |
| `split_part.hpp` | `SplitPart`, the range and slice-order place of one part; it includes no SYCL header, so `partitioning` reads it without SYCL |
| `node_facts.hpp` | `NodeFacts`, the name, system, labels and devices of one machine |

Every name is declared in `SushiRuntime`. `topology` reads the filter, `device` fills the
descriptions, `scheduler` reads the policy and fills the pool, and `api` passes all of them to and
from the caller, so the module sits in the foundation tier, below the four. `api` fills `NodeFacts`
and returns it from `Runtime::topology()`; `cluster_load` and `offload_coordination` read it.

The module has no source: its headers define plain records and the constexpr functions of
`device_filter.hpp`. Its tests are in `tests/foundation/machine/`.

## device_filter.hpp

`admits_class()` returns whether a filter accepts a device class; a device SYCL reports under no
listed class (`DeviceKind::Other`) is always accepted. `admits()` adds the fp64 check. Discovery
calls both, so the decision is the same values-only function the tests call.

### require_fp64

A kernel using `double` on a device without `sycl::aspect::fp64` fails at launch with a
driver-shaped error that names neither the device nor the reason. Setting require_fp64 moves the
failure to discovery, where the offending device is simply not selected and the choice is logged. It
is off by default: a single-precision workload has no reason to lose a device over it.

### require_kernels

A program holds kernels for the architectures it was compiled for. With require_kernels on, the
default, discovery drops a device none of them runs on. A program that uses a device for its memory
alone, or compiles its kernels while it runs, turns it off.

## pin_policy.hpp

### PinPolicy

Pinning is what lets a host application reserve cores: bound workers cannot drift onto the core the
render or audio thread is using. Float gives that up in exchange for letting the OS scheduler move a
worker off a core that a higher-priority thread has taken over. That is the better trade on an
oversubscribed machine or inside a container whose CPU allowance is enforced by quota and not by
affinity.

## replay_lanes.hpp

### ReplayLanes

A replayed plan is recorded as one command graph, and the shape of that graph sets how much of the
plan runs at once on the device. `Single` records the plan's order as one chain, so every node waits
for the one before it. `EveryEdge` records every dependency the plan holds and nothing else, so every
independent node may run at once. `Costed`, the default, records up to three candidates: the lane
count whose step a cost model of the device's measured launch, root, sink, node and edge costs
predicts shortest, every edge, and one lane. It runs the plan's first steps on each in turn, times
them and keeps the fastest. `docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md` holds the model and
`docs/design/GRAPH_REPLAY/LANE_RACE.md` the race.

## node_facts.hpp

### DeviceFacts and DeviceDescription

`DeviceFacts` is not `DeviceDescription`. It leaves out the SYCL backend, the NUMA node, the index
and the compute-unit count, which mean nothing on another machine, and it includes no SYCL header,
so a module that only moves facts between machines does not compile against SYCL.

## worker_pool.hpp

### WorkerPool

The settings are what the caller asked for; WorkerPool is what the runtime could give. They
diverge when the requested core range does not fit the machine, or when the count exceeds
K_MAX_WORKER_THREADS. A host that reserved cores should verify against WorkerPool and not
against its own request, because a reservation is only worth something if it actually happened.

## node_split.hpp

### NodeSplit

A node states that it may run in parts with a `NodeSplit` in `NodeOptions::split`. Every field is
data, so two splits compare with `==` and `PlanCache` reuses a plan whose split nodes declare equal
splits:

| Field | Holds |
| --- | --- |
| `axis`, `extent` | The axis to cut, an index the consumer defines, and its length |
| `reads`, `writes` | One `OperandMap` per operand a part touches: the operand's position among the node's bound operands and its `RangeMap` |
| `operation`, `parameters` | The registered operation that runs one part, and the 64-bit words it receives, at most `K_MAX_SPLIT_PARAMETERS` (32) |
| `grain` | The unit a part's bounds are a multiple of; 1 by default |
| `cost` | The `PartCost` of one part, or an unstated cost that leaves the node's own share |
| `join` | `JoinKind::None`, or `JoinKind::Fold` with the operation that folds each part in slice order |

`NodeOptions` holds it as a `std::shared_ptr<const NodeSplit>`, so a node without a split carries one
null pointer. The runtime decides how many parts there are and where each runs; the consumer
registers the kernel of each operation. Recording a node whose split names no operation, writes no
operand, has grain 0, folds with no operation, carries more than `K_MAX_SPLIT_PARAMETERS` parameters,
or whose bytes or cost over `[0, extent)` pass 2^64 is refused with `InvalidArgument`.

A split has its own cap on parameters, beside a node's `NodeOptions::K_MAX_PARAMETERS` (8). A node's
parameters are stored inline in an array of 8; a split's live in a `std::vector`, so the cap is a
refusal bound against a malformed split or frame, not a storage size. It is 32 because the largest
need stated today is under 16 words: a complex double GEMV needs 545 bits, a GBMV 609. A part sent to
a worker carries every word; see `modules/extension/wire/README.md`.

### RangeMap

The maps are the only place a part's bytes come from. `region_of()` gives a `SplitPart` its
`ByteRuns`: `run_count` runs of `run_length` bytes, `run_stride` apart, from `start`. A `WholeMap`
gives every non-empty part the whole operand; a `BandMap` gives part `[b, e)` the bytes
`[offset + b * stride, offset + e * stride)`; a `WindowedBandMap` gives one window of each unit, `pitch`
apart; a `PanelMap` gives the same band of each of `rows` runs, such as a column panel of a row-major
matrix; a `BoundedBandMap` is a `BandMap` cut at `end`, so the last part of an axis whose last unit
is short, such as the last leaf of a fold, names no byte past the operand. Every form gives an empty part, and a part of units that hold no byte, `ByteRuns{}`: no run,
start 0. `fits(extent)` says whether every part of `[0, extent)` gets bytes that fit in 64 bits; the
largest is the part that ends at `extent`. A new form is a new alternative of `RangeMap::Form`; the code
that reads a map calls `region_of()` and never branches on the form.

### PartCost

A `CostTerm` prices a part `[b, e)` as `fixed + linear * (e - b) + slope * (b + ... + e - 1)`, in integers
with no rounding, and 0 for an empty part. No term is negative, so the whole range `[0, extent)`
counts the most, and `fits(extent)` checks that count alone. `PartCost` holds one term for operations and one for bytes;
the partitioner prices a part's operations by it when it is stated.

### PartKernels and LocalPartKernels

`PartKernels::submit()` runs one part of a registered operation: it receives the operation, the split's
parameters, the part, the queue of the part's device, the events the part waits on and the node's
pointers bound on that device, and returns the event of the work it submitted, or `InvalidArgument`
for an operation it does not hold. `LocalPartKernels` is the in-process registry, filled with
`register_kernel()`; a runtime takes one through `AdvancedControls::install_part_kernels()`.
