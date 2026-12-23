# Work sharing

A page of [global handle](README.md). It says how one node's work is cut and shared among the
devices of a machine and the machines of a cluster, so that a step costs less than it does on the
best single device. [Partitioning](PARTITIONING.md) places whole nodes and holds the model this
page prices with.

## The problem

A node can state a split today: `NodeSplit` names an axis, its length, the regions a part touches,
a callable that runs a part and a callable that joins the parts. The partitioner sizes the parts by
modelled speed, prices the bytes each part moves and keeps the split plan only when the modelled
step falls. Four things keep this from serving a caller:

1. The partitioner runs only when a device profile file or a journal replay is set. Without one no
   split is ever taken, so SushiAI wrote its own row sharing above the runtime.
2. The parts are sized from the static profile, on the assumption that cost is linear along the
   axis and that a device's speed does not depend on the size it is given.
3. A part is three callables. A callable cannot be compared, so a node that states a split is built
   anew on every recording, and it cannot cross a wire, so a part cannot run on another machine.
4. The join waits on the host for every part and then calls `combine` on the host.

Only matrix products state a split. Every other divisible family of SushiBLAS states none; that
side is the `WORK_SHARING` page of SushiBLAS's `LAYERED_EXECUTION` topic.

## The ruling

A divisible node states its work as data, and the runtime shares it. The consumer says what a
sub-range touches and which registered operation runs it; the runtime decides how many parts there
are, how large each is and where each runs, among every executor it knows: the devices of this
machine and the devices of each live worker. The consumer names no device and no machine.

Sharing is off until the caller turns it on for a runtime. With it off, every node runs whole, as
today.

A share is given only when the modelled step is shorter with it than without it. That rule is in
force today and stays the one test: an executor that makes the step slower receives nothing.

## What the evidence says

The work this page rests on, with what each showed. The numbers are the authors'; none was
measured here.

| Finding | Source |
| --- | --- |
| A static split between a CPU and a GPU loses; only splits that adapt while running gain. A guided dynamic split gave 1.65 times the GPU alone on average. | Nozal and Bosque, "Exploiting co-execution with oneAPI", 2021 |
| A device's speed is a function of the size it is given, and a constant-speed model divides wrongly where the function bends. | Lastovetsky and others, functional performance models, 2012 |
| An executor is chosen by execution time plus transfer time, from a calibrated bus model; the calibration of an idle bus underestimates a busy one. | StarPU, the `dmda` family of schedulers |
| What a sub-range of the work reads and writes is stated as a pure map from the sub-range to buffer regions, and the written regions of two parts never overlap. | Celerity, range mappers |
| A sum is bitwise the same for every split only with an accumulator whose result does not depend on order, or with a fixed tree whose leaves no split cuts. | Ahrens, Nguyen and Demmel, reproducible summation, 2015 |
| The shortest time is not the least energy; the GPU alone often uses the least. | Nozal and Bosque, as above |

Two of these change what is built here. The split must adapt from measurement, not from a file, and
the model must hold speed by size. The third decides the interface: a range map as data.

## The design

### A part is data

`NodeSplit` keeps `axis` and `extent` and replaces its three callables:

| Field | Holds |
| --- | --- |
| `reads`, `writes` | One `RangeMap` per operand: the region of the operand a part `[first, last)` touches |
| `operation` | The `OperationID` of the registered operation that runs a part |
| `parameters` | The node's parameters, the bytes the operation reads beside its range |
| `grain` | The unit a cut must fall on; 1 when any cut is allowed |
| `cost` | `PartCost`: the operations and moved bytes of a part, as two `RangeMap`-style linear terms |
| `join` | `JoinKind`: `None`, or `Fold` with the operation that folds the parts' partial results |

A `RangeMap` is a closed set of forms, each a few integers: the whole operand for every part, a
band along one dimension (`offset + first * stride`, `length = count * stride`), and the product of
a band with a fixed window. A form that the set lacks is added as a new alternative with its own
`region_of(part)`; nothing that reads a map branches on the form.

Data in place of callables gives three things at once. Two splits are compared field by field, so a
node that states one is [reused](../LAYERED_EXECUTION/PLAN_REUSE.md) like any other. A part crosses
the wire as `operation`, `parameters` and a range. And the regions of a part are computed without a
call into the consumer and without allocation.

Set aside: keeping the callables and adding a serialised twin beside them. Two statements of one
split would have to agree, and nothing would check that they do.

### The registered operation of a part

A part runs through the kernel registry the distributed extension already has: an operation name,
its parameters and its buffers. The registry gains one argument to a kernel, the part's range. A
local part and a part on a worker run the same registered kernel; the only difference is the queue.

`slice` on a device of this machine is therefore the registry's lookup and one submit, and the
`TASK_DISPATCH` frame gains the range. The wire version moves by one.

### Executors

`PartitionModel` lists executors, not devices. An executor is a device and the link that reaches
it: none for a device of this machine, or the link of the worker that owns it. Everything the
partitioner reads from a device it reads from an executor, so the sizing, the pricing and the
list scheduling do not learn what a machine is.

The link gives the transfer model of a remote executor: latency plus bytes over bandwidth, both
measured. `WorkerLoad` has the round-trip time; it gains the bandwidth measured over the transfers
the link has carried, with the same exponential weighting as the device times.

An executor is named by where it runs, a local queue or a worker's device (`PartExecutor`), not by
its `DeviceKey`, which two machines can share. An executor behind a link takes parts of a split
and never a whole node: whole nodes are placed on this machine, so a remote executor only ever
receives work that states what it reads and writes. A part out on a worker takes one of the jobs that
worker admits, as a whole task does, and a part that finds none free runs on this machine.

A part runs through `PartRunner`: `QueuePartRunner` submits it to a local queue, and the remote
runner sends it to the worker that owns the device. Each completes one share of the node; the node
completes, and releases its successors, when its last share arrives, so nothing waits on the host.
A part the worker cannot run, or one held by a worker that is lost, runs again on this machine
under a new task id, and the worker is given no further parts.

A plan gives a worker only parts it can run when the plan is made. A part's dispatch names every
buffer of its kernel, and a worker can pull only a buffer the consumer shared with the cluster. The
problem therefore asks the linked executors whether they know each of them, and a split over an
unshared buffer is cut among this machine's devices alone. A graph planned before a worker came,
left or refused parts is planned again before its next run: the source of the linked executors
counts those changes, and the graph compares the count with the one it was planned at. Sharing a
buffer moves no count, since a consumer may share one in every step; a buffer is shared before the
first run of a graph that uses it.

Two kinds of node are never cut: one the consumer placed, on a device or by a placement rule, and a
late-bound one, whose window a step sets while a part covers a range fixed at the plan. A node fixed
to a device by the home of the buffers it writes runs whole there, but its parts may run on any
executor: each part writes a slice that lives on its own device, or, for a part behind a link,
wherever the planner homes it, and the coherence planner copies every slice to the buffer's home. A
graph with one split node is partitioned even when every buffer already has a device.

When every part ran in the join queue's context, the parts are joined with a barrier, which holds
no host thread; otherwise a host step joins them, since a barrier takes only one context's events.

### Speed by size, learned while running

`ProfileStore` holds, for each executor and operation kind, the time measured at each size bucket
(powers of two of the part's operations). A lookup interpolates between the two nearest buckets; a
size outside the measured range uses the nearest bucket's rate. A kind with no measurement on an
executor uses the static profile, as today.

`size_split` sizes the parts so that their modelled finish times are equal, by bisection on the
finish time over the executors' speed functions, and rounds each cut to `grain`. With constant
speeds this gives today's proportional shares.

The partitioner is on whenever sharing is on. A profile file becomes one way to seed the store, not
the switch.

Each run's part times reach the store, and `decide_rebalance` replans when a part runs outside the
margin of its model, as it does today for whole nodes.

Set aside: guided self-scheduling with many small chunks per executor. It adapts within one run,
but every chunk is a launch, and a recorded graph is run step after step, so the persistence of one
step into the next gives the same adaptation without the launches.

### What a remote part sends back

A remote part returns only the bytes it writes. `TASK_DISPATCH` carries the byte runs of the part's
write regions, the worker sends those runs alone, and the master lands them in the instance of the
join device, refusing a chunk outside them. Every part of a node writes the version current at the
node's start, and the node raises it once when it completes. Inputs travel whole. An operand the
part updates is an input too, named after the others, so the worker starts from the bytes the operand
held before the node; the part kernel sees that copy past the operands of its split. Where the master
keeps the bytes of such a part until it ends is on
[a page of layered execution](../LAYERED_EXECUTION/DISTRIBUTED_MEMORY.md).

### The size of a part's parameters

A split's parameter words have a cap of their own, 32, apart from the eight inline words of a node.
The words live in a vector, so the cap bounds what a frame may claim, not what a node stores; the
widest part a consumer states today takes under 16.

### The break-even grain

A part smaller than the launch and transfer it costs is not cut. `size_split` drops an executor
whose share, at its own speed, takes less than its launch latency plus the transfer of its regions,
and gives its share to the others. The launch latency of an executor is measured the same way as
its speed.

### The join

A split with `JoinKind::None` has no join node: the node's successors wait on the parts.

A split with `JoinKind::Fold` gets one join node, inserted by the coherence splice, that depends on
the parts and runs the fold on the device of the lowest part, after the planned copies bring the
other parts' partials there. A copy is a node that runs before its target, so only a node of its own
lets a copy land between the parts and the fold. With one memory space there is nothing to copy, and
the fold is a command after the parts in the same dispatch. Dispatch waits on nothing.

Bits: the parts of a fold are cut on `grain`, and the fold combines the partials in ascending range
order. A consumer that needs the same bits for every split sets `grain` to the leaf of its
reduction tree and folds leaf results, so the partial list does not depend on where the cuts fell.
The runtime guarantees the cut alignment and the order; the arithmetic is the consumer's.

### Energy

The partitioner minimises time. The static profile holds each executor's power when the consumer or
the probe gives it, and the sharing switch takes an objective: `Time`, or `Energy`, which minimises
the sum of power times busy time and accepts a split only when that sum falls. An executor without
a stated power is never preferred under `Energy`.

A split is sized so that every executor, local or remote, finishes at one modelled time, and a
remote executor's link prices its bytes. The objective is a unit of its own, so the sizing does not
change when one is added.

### What a caller writes

`Runtime::set_work_sharing(WorkSharing)` with `Off`, `Time` or `Energy`. Nothing else: no device,
no share, no file.

## What is not decided here

- The bandwidth and latency between the owner's machines are not measured (R13 of layered
  execution). The remote transfer model is built and tested over the in-process transport; its
  numbers on a real link are unknown.
- Whether a worker's share should be cut again among the worker's own devices by the worker's
  partitioner, or by the master's with the worker's devices listed as executors. This page lists
  them as executors, which keeps one sizer; a cluster large enough to make that list long has not
  been measured.
