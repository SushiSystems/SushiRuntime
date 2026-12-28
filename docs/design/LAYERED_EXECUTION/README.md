# Layered execution

**Status:** Open — phases 13, 14, 17, 24, 27, 30, 33 to be verified
**About:** What SushiRuntime adds so that SushiBLAS, SushiAI and SushiEngine can say where their work runs without writing it into their code: a placement vocabulary on every node, a description of...
**Modules:** `modules/engine/scheduler`, `modules/engine/task`, `modules/surface/api`, `modules/extension/cluster_load`, `modules/extension/cluster_monitor`, `modules/extension/dispatch_deduplication`, `modules/extension/dispatch_executor`, `modules/extension/distributed`, `modules/extension/frame_transport`, `modules/extension/in_process_transport`, `modules/extension/link_security`, `modules/extension/master_link`, `modules/extension/network_socket`, `modules/extension/offload_coordination`, `modules/extension/pending_tasks`, `modules/extension/process_environment`, `modules/extension/scripted_worker`, `modules/extension/transport`, `modules/extension/wire`, `modules/extension/worker_types`

## Problem

What SushiRuntime adds so that SushiBLAS, SushiAI and SushiEngine can say where their work runs
without writing it into their code: a placement vocabulary on every node, a description of the
machines and devices, placement rules a person writes, and the needs of a training run over
several machines.

Each repository of the stack holds its own share of this work in a document of this name:

| Repository | Its share |
| --- | --- |
| SushiRuntime | This document: placement, topology, rules, the distributed layer's needs |
| SushiBLAS | `docs/design/LAYERED_EXECUTION/README.md`: an engine without its own graph, the per-index seam, two general operations, the cluster module |
| SushiAI | `docs/design/LAYERED_EXECUTION/README.md`: data-parallel training over five machines; it also holds the programme's backlog entry |
| SushiEngine | `docs/design/EXECUTION/README.md`: two lanes behind one contract (SushiRuntime with SushiBLAS, or the engine's own native runtime and BLAS), placement scopes, continuum domains on several machines in the runtime lane |

The runtime as the source stood on 2026-10-19 and 2026-10-20:

### One machine

A tracked node (`kernel()`, `task()`) runs on the device that owns the buffer of
its first write region, else of its first read region; a node that names no buffer runs on device
0 (`modules/engine/task/source/node_placement.cpp`, `placement_of()`; `K_DEFAULT_PLACEMENT = 0`).
A buffer belongs to the device it was made on; a copy a plan adds on another device does not move it.
A node whose buffers span two devices runs with the copies the coherence planner adds
(`modules/engine/coherence`, GLOBAL_HANDLE). Only the untracked verbs take an `On`,
whose default is `On(DeviceIndex{0})` (`api/graph/recorder.hpp`). `Runtime::buffer<T>(count,
device = DeviceIndex{0}, residency = Residency::Shared, alignment = 0)` places a buffer
(`api/runtime/runtime.hpp`). So on one machine the device of a tracked node already follows its
data, and the device of the data is written at each allocation.

### `NodeOptions`

holds `width`, `name`, `operation` and up to 8 `parameters`
(`api/graph/node_options.hpp`). It has no placement field. `TaskMetadata` has an internal
`priority` and a `numa_affinity` that graph placement does not read.

device never appears during a run.

A value the host reads while a graph runs lives in `Residency::Host`. A debug build checks the
element and range accessors of `Buffer` and `State` against the regions the plans in flight write
and logs an `ERROR` with the caller's line. An accessor that returns an address is not checked,
because a recording captures those.
 node leaves the machine when it names an operation an alive worker
registered and every buffer it touches is shared. `ClusterOptions::policy` takes an
`OffloadPolicy` whose `pick_worker(const NodeOptions&, span<const WorkerLoad>, est_bytes)` returns
a worker id or nothing; `WorkerLoad` holds `worker_id`, `alive`, `inflight`, `free_mem` and
`rtt_micros` (`cluster_load/offload_policy.hpp`). `HELLO` carries a nonce, a build id and a node
name; `TASK_DISPATCH` carries the task id, the operation, the name, the parameters and the buffer
handles (`wire/wire_messages.hpp`). The protocol is version 3 (`wire/wire_frame.hpp`). A worker
runs every kernel on device 0, one at a time (KI-6, `worker_agent.cpp`, `K_DEVICE_INDEX = 0`).
Nothing in the layer is measured (RW-21, RW-22).

## Solution

### Roles

| Layer | Knows | Decides | Never |
| --- | --- | --- | --- |
| SushiRuntime | Machines, devices, memory, links, load | Where a node runs, by the rules it was given, else by its default | What a node means |
| SushiBLAS | What an operation is, its operands and their size | Nothing about place | Sees a machine's name |
| SushiAI, SushiEngine | Their own field: a replica, a physics island | The placement scope their work records under, and the default rules their configuration implies | Touch a transport |
| The person running it | The hardware and the priorities | The rules | |

The runtime is an orchestration layer and computes nothing of its own
([the architecture, section 1](../../architecture/ARCHITECTURE.md)). That stays true: everything
below is placement and transport.

### The owner's rulings

Made on 2026-10-19.

| # | Subject | Ruling |
| --- | --- | --- |
| 1 | Rule format | The runtime offers the rule model and an API that builds it. It reads no rule file; each application reads its own format and builds the rules through the API |
| 2 | Matching | A rule matches a node by placement class, class prefix, placement key and operation name. No regular expressions |
| 3 | Conflicts | The rule with the larger `priority` wins; between equals, the one added first |
| 4 | Absent target | A rule says what happens when its target is absent: `local`, `wait` with a bound, or `fail`. The default is `local` |
| 5 | Changing rules | A rule set is given between two runs and takes effect at the next compile of a graph |
| 6 | Topology | A worker reports its name, its devices and its operating system by itself; a person adds labels with `--label key=value` |
| 7 | Nested scopes | The inner scope wins |
| 8 | Protocol | The wire moves to version 4 |
| 9 | Local devices | Rules choose among the devices of one machine as well, from the first phase |
| 10 | Order | This document's work comes first; SushiBLAS follows, then SushiAI. SushiEngine moves in parallel |

Made on 2026-11-07, in the test review.

| # | Subject | Ruling |
| --- | --- | --- |
| 11 | Installing an offload coordinator | A runtime starts with no coordinator. `AdvancedControls::install_offload()` installs one or removes it between runs and forwards to the context; the next compile of each graph follows the change |
| 12 | Seams for tests | A seam a test needs is a constructor or function parameter, or an overload, whose default keeps today's behaviour, so existing callers compile unchanged |
| 13 | Adapters of the ports | The in-memory adapter of a port ships beside the port: `InMemoryOffloadCoordinator` and `RefusingOffloadSink` in `task`. A coordinator that completes nodes on a thread of its own is test code, in `tests/support/` |
| 14 | Seams for small tests | The five seams of the industrial-testing spec are built in this repository and are public, so SushiBLAS and SushiAI test on them: a clock, a deterministic executor, a host-only graph and plan core, a threadless transport and a fake device. The earlier rulings that left a test medium for want of a seam are overturned; a logic test moves onto its seam as `Small_` and one `Medium_` test is kept per boundary |
| 15 | Clock | `Clock` in `core`, with `SteadyClock` and `ManualClock`; a part that times or waits takes one |
| 16 | Deterministic executor | `SeededExecutor` in `core` runs posted jobs one at a time on the calling thread in an order a seed fixes; a test owns it and steps it |
| 17 | Fake device | `Runtime::create_host(HostRuntimeConfig)` builds a runtime with no device, queue or thread: host devices in `DeviceQueueSet`, host memory from `HostUSMSource` under `USMAllocator`, and `HostExecutionEngine`, which runs each node as a job of the config's executor and stamps recorded dispatches from its clock. Every run goes to the engine, never to the in-order chain. Host nodes and launches over a count or an `Extent` run, through `Node::host_form`; an `NdRange`, a raw command group, a queue body, a device-sized and a late-count launch fail with `Unsupported`, and their tests stay medium as the kernel boundary |
| 18 | Host-only graph and plan core | Recording, compiling, plan caching and refusals reach no device, so they run on a host runtime; a test of that logic constructs its own host runtime per test (`tests/support/host_runtime.hpp`) |
| 19 | Threadless transport | `InProcessTransport` runs on a `SeededExecutor` and a `Clock` given to it, in place of its own thread, and passes `TransportContract` small (RW-87) |
| 20 | Executor port | `Executor` in `core` (`post()`, `run_one()`) is the port; `SeededExecutor` and `ThreadPoolExecutor` implement it and pass `ExecutorContract`. `HostRuntimeConfig`, the host engine and the transport's drive hold `std::shared_ptr<Executor>`. `Runtime::create_host()` keeps only the release check inline and builds the runtime in the library |
| 21 | Offload host | `begin_idle_change()`, `end_idle_change()`, `install_offload()` and `offload_sink()` leave `ExecutionEngine` for `OffloadHost`, which only `SchedulerExecutionEngine` implements. `RuntimeContext` keeps the `OffloadHost` it set at `create()`; a host context has none, hands out a `RefusingOffloadSink` and refuses a coordinator. `ExecutionEngine` keeps no default that stops the process: `submit()` and `complete()` are pure |
| 22 | Device copies and drivers | `USMSource::copy()` moves bytes on a device (`std::memcpy` on the host, `queue.memcpy()` on SYCL) and `USMAllocator::copy()` picks the owning device. A device's driver is `DeviceDescription::driver_version`. `DeviceQueueSet::holds_queues()` is deleted, and a set of host devices holds no queue slot |
| 23 | Transport drive | `InProcessTransport` takes one `TransportDrive`, never null: `ThreadDrive` (a thread, the steady clock) or `ExecutorDrive` (an `Executor`, the clock it was given). The endpoint reads only the drive's clock. Both pass `TransportDriveContract` |
| 24 | Nothing process-wide on the host path | `Runtime::create_host()` installs no fatal-log handler; a small test installs nothing process-wide |
| 25 | Internal adapters | The host engine's class lives in `execution/source/` and is reached as an `ExecutionEngine`; `HostContextParts` is gone, `RuntimeContext::create_host()` takes its three values and, when given, a topology provider and a distance model, as `create()` does. The USM adapters' classes live in their source files behind `make_host_usm_source()` and `make_sycl_usm_source()`. `sycl_usm_source.hpp` includes no SYCL header: its factory takes `SYCLQueues`, which `make_sycl_queues()` of `sycl_queues.hpp` builds, so that header alone holds `<sycl/sycl.hpp>`; `usm_allocator.hpp` includes no SYCL header |
| 26 | Exceptions on the host | A host run translates exceptions with the SYCL-free `Detail::translate_exceptions` of `core`; `Node::run_on_host()` holds the "no host form" refusal beside the node kinds. `scheduler` is a declared dependency of `execution`, so `name_failure()` stays where it is |
| 27 | Host machine | `make_host_topology()` in `topology` builds the host context's provider, distance model and devices |
| 28 | Owner promise of a USM source | A shared or device allocation, an interior address included, resolves to its device on both adapters; host memory resolves to none. `HostUSMSource` keeps the extents it needs for it |

### Out of scope

- Moving data between two devices or two machines on the caller's behalf. The planned copies
  belong to [GLOBAL_HANDLE](../GLOBAL_HANDLE/README.md), which owns that decision.
- A rule file format. Each application reads its own.

## Literature review

None.

## Design

### Placement class and key

A node carries two more facts in `NodeOptions`: a placement class, built from a dotted name
such as `sushiai.replica` or `sushiengine.continuum`; and a placement key, a
`std::optional<std::uint64_t>` such as a replica or a domain-tile index, where 0 is a key like any
other. Both default to none.

`PlacementClass` is a value type built from the name at compile time, as an `OperationID` is.
It holds the 32-bit FNV-1a hash of the whole name and the hash of each prefix that ends before a
dot, at most `K_MAX_PREFIX_DEPTH` (4) of them: `sushiengine.continuum.fluid` holds the hashes of
`sushiengine.continuum.fluid`, `sushiengine` and `sushiengine.continuum`. A rule for a class compares
the whole-name hash. A rule for the prefix `sushiengine.*` looks for the hash of `sushiengine`
among the prefixes, so it matches every class below `sushiengine` and not `sushiengine` itself.
The class stores no name, so it is trivially copyable and has no owner whose life a plan
depends on. A rule prefix with more than `K_MAX_PREFIX_DEPTH` segments is refused by the checks
of `PlacementRules`.

Set aside, on 2026-10-24: keeping the name beside its hash. It lets a prefix of any depth match,
but every node or every scope then owns a string that must outlive each plan built from it, for
a match the compile makes once per node.

The operation says what a node computes and comes from the library that records it. The class
and the key say which group it belongs to and come from the caller that owns the graph. The same
`gemm` is `sushiai.replica` inside a training step and `sushiengine.continuum` inside a simulation
tick.

### Scopes

```cpp
SushiRuntime::PlacementScope scope = runtime.placement_scope("sushiengine.continuum", domain_tile);
auto positions = scope.buffer<float>(count);            // the device the rules give the scope
recorder.within(scope, [&](SushiRuntime::Recorder& r)   // every node recorded here carries it
{
    // continuum recipes and SushiBLAS operations alike
});
```

`Runtime::placement_scope()` returns a value that names a class and a key, holds the runtime's
context and machine facts, and resolves, through the rules in force, to a target. A buffer allocated through the scope lands on the scope's local
device. `Recorder::within()` stamps the scope's class and key on every node recorded inside the
callable that has none of its own. Scopes nest, and the inner one wins. Nothing is held in a
thread-local: the scope is passed, never ambient.

An explicit `DeviceIndex` or `On` always wins over a scope. A node recorded outside every scope
behaves as it does today.

### Topology

`NodeFacts` describes one machine: its name, its operating system, its labels, and one
`DeviceFacts` per device (kind, name, memory in bytes). `Runtime::topology()` returns the local
machine's facts, built once when the runtime is created.

The records live in the public module `machine`, beside `DeviceDescription` and `DeviceKind`,
since `api`, `wire` and `cluster_load` all read them and `machine` sits below the three.
`DeviceFacts` is not `DeviceDescription`: it leaves out the SYCL backend and the NUMA node, which
mean nothing on another machine, so it can cross the wire between two builds.
`OperatingSystem` is a closed enumeration (`Unknown`, `Linux`, `Windows`).

A worker sends its own facts in `REGISTER` each time it connects, and the master keeps them with
that connection. A policy that goes by names and labels therefore finds the same worker after a
reconnect, when its `PeerID` is a new one.

Labels are `key=value` pairs. A worker takes them from `--label` (repeatable) and from
`SR_WORKER_LABELS`; a master takes them from its `RuntimeConfig`, which also names the machine
(the host name when left empty). A label whose key is empty, holds `=` or repeats an earlier
key is refused by `Runtime::create()` with `ErrorCode::InvalidArgument`, the code the checks of
`PlacementRules` return too.

### Rules

```
PlacementRule
    match      class | class prefix ("sushiengine.*"), key (optional), operation name (optional)
    target     machine: a node name or a label; device: an index, a kind, or a least memory
    priority   integer, larger wins; equals resolve by insertion order
    if_absent  local | wait(bound) | fail
    deadline   optional; overrides the cluster's task_deadline for the nodes it places
```

`PlacementRules` builds a rule set and checks it: a rule with no match, a prefix without its
`.*`, a negative bound or a target with neither machine nor device is refused with a `Result`
error, since rules come from files the runtime does not read. `Runtime::set_placement_rules()`
takes a set between two runs and is refused while a run is in flight; the next compile of a
graph reads it. The compile resolves each node's class, key and operation to a target once, so a
replay reads no rule.

The rule model is the public module `placement` (foundation tier, after `core` and `machine`),
so that `api` resolves rules at compile time and the distributed layer picks workers by the
same code. A rule is plain data a caller fills from its own format:

| Part | Fields | Refused when |
| --- | --- | --- |
| Match | `placement_class` (`a.b` exact, `a.b.*` prefix, empty for any), `key`, `operation` (a name, empty for any) | all three empty; an empty segment; a `*` other than a trailing `.*`; a prefix deeper than `K_MAX_PREFIX_DEPTH` |
| Target | `machine_name` or `machine_label`; `device_index`, `device_kind` or `device_min_memory` | no machine and no device; two machine fields; two device fields; a label key empty or holding `=` |
| Policy | `priority`, `if_absent` (`Local`, `Wait` with a `bound`, `Fail`), `deadline`, `name` | a `Wait` bound or a deadline that is not positive |

`PlacementRules::add()` checks a rule, keeps it and its hashes, and returns
`ErrorCode::InvalidArgument` naming the rule. `resolve(class, key, operation)` returns the
position of the winning rule or none. A rule with a key matches only a node with that key. The
device index is a `std::size_t`, since `DeviceIndex` is declared in `api`, above `placement`.

With no rule set, or for a node no rule matches, the runtime does what it does today: the data's
device on one machine, `LeastLoadedOffloadPolicy` across machines.

### Local devices

On one machine the rules decide where data lives, and the existing rule that a tracked node runs
where its first write lives does the rest. A scope's buffer lands on the device its rule names.
An untracked verb takes `On(scope)`. Placement here chooses the device a node runs on; how a
buffer that lives elsewhere reaches that device is [GLOBAL_HANDLE](../GLOBAL_HANDLE/README.md)
phase 4.

A rule whose device is absent on this machine, such as device 1 on a one-device machine, follows
its `if_absent`.

A scope resolves its device when it is asked, by `PlacementScope::buffer()` or by `On(scope)`,
against the rules in force at that moment, so a scope opened before `set_placement_rules()`
follows the new set. The winning rule's machine part is matched against `Runtime::topology()`: a
machine name or label that is not this machine's makes the target absent here. Its device part
picks the device of that index, the first device of that kind, or the first with at least that
much memory. A scope no rule matches, or a rule with no device part, gives device 0, as today.
When the target is absent, `Local` gives device 0, `Fail` returns `ErrorCode::InvalidArgument`
naming the rule and the device, and `Wait` gives device 0 at once, whatever its bound: a local
device never appears during a run.

### Several machines

`RulePlacement` replaces the decision of the `OffloadPolicy` when a rule set is in force. The
decision a policy returns grows from "a worker or nothing" to one of: a worker and a device on
it, local, wait, or fail. `wait` holds the node until the target is alive or the bound passes,
then applies `local`; `fail` ends the run with a `Status` that names the rule and the target.
`TASK_DISPATCH` carries the device the decision named, and the worker runs the kernel through its
scheduler on that device, which closes KI-6.

The owner chose on 2026-10-24 how the worker reaches its scheduler: `Interop::borrow()` wraps the
memory of the worker's buffer cache as `Buffer`s the recorder tracks, without taking ownership,
and each dispatch is one task placed on its device; a batch of dispatches runs in one graph run,
so dispatches over disjoint buffers overlap and writers of one buffer keep their order, and each
result leaves when its kernel ends, so the master refills the worker during the run. He also
ruled that a stated placement wins over the device that owns a node's memory when both share a
SYCL context, and is refused when they do not, so the cache allocates through the runtime.

### What a training run over several machines needs

From SushiAI's `docs/design/LAYERED_EXECUTION/README.md`, where a replica of a model is one registered
kernel that runs a whole compiled step:

- a registered kernel may run a compiled graph on the worker's runtime from the exec thread, and
  its local fallback may do the same inside a run of the master's graph; if a graph cannot run
  inside a task of another run, SushiAI runs its master replica on a second `Runtime`. Phase 11
  answered no for both: a worker runs each dispatch as a task inside a graph run, and a nested
  `Graph::run()` on the same runtime is refused with `InvalidState` by the run-in-progress guard
  before it touches the pool, without deadlock. A second `Runtime` in the same process has its own
  run marker and runs the inner graph, at the cost of a second device context, its own scheduler
  pool, and one outer pool thread held for each kernel in flight; so a replica runs its compiled
  step on a `Runtime` of its own, on the worker and on the master;
- a shared buffer that a task on the master writes gets a new version, so a worker's cache does
  not serve stale parameters. Phase 12 answered yes: `LocalCompletion::complete()` raises the
  version of what a local node wrote when it completes, so the next dispatch carries the new
  version and a worker holding the old one pulls; two local writes before one dispatch raise it
  twice and cost one pull;
- a rule's `deadline`, so a replica of a large model is not taken back while it works.

### What the wire carries

`REGISTER` holds the operating system, the device list (kind, name, memory) and the labels.
`TASK_DISPATCH` holds the target device index. The header and the first three fields of `REJECT`
and `GOODBYE` are frozen, so a peer of another version is refused in words. The golden bytes of a
message and the version table of the module README change in the same commit as its layout.

### The scheduler's submit funnel

The opt-in submit funnel of the scheduler is designed on [a page of GRAPH_REPLAY](../GRAPH_REPLAY/SUBMIT_FUNNEL.md).

### Several steps per launch

The step loop that replays several steps per launch, `run_in_order` in `layer_steps.cpp` over a
`ReplaySubmitter`, is designed on
[a page of GRAPH_REPLAY](../GRAPH_REPLAY/REPLAY_COST_MODEL.md#phase-18-several-steps-per-launch).

### A recording that survives plan reuse

The capture fingerprint on `Node` in `modules/engine/task`, the fingerprints the emitters of
`modules/surface/api` write into a `NodeDescription`, and the reuse in `plan_cache.cpp` that keeps a
replay's recordings and marks the plan rebound are designed on
[a page of GRAPH_REPLAY](../GRAPH_REPLAY/REPLAY_COST_MODEL.md#phase-19-a-recording-that-survives-plan-reuse).
`RuntimeConfig::replay_lanes`, which picks the lane planner of phase 17, is ruling 8 of GRAPH_REPLAY.

### Release at submit

A worker that submits a kernel node claims each successor that waits on that node alone and submits
it at once, ordered by the node's event. The rulings D1 to D6 are on [its page](RELEASE_AT_SUBMIT.md).

### Memory of the distributed layer

Where the bytes of a task are while it is away from its master, which thread may touch them, and
when, is designed on [its page](DISTRIBUTED_MEMORY.md).

### Security of the link

How a master and a worker prove the secret, how every later frame is sealed, and what a connection
that has proved nothing may cost the master, is designed on [its page](LINK_SECURITY.md).

### Run placement

A caller's policy that sends a whole run of a graph to the device or to the calling thread is
designed on [its page](RUN_PLACEMENT.md), with the owner's rulings of 2026-11-14.

## Phases

Hierarchy first: the vocabulary, then what records it, then what decides on it, then the wire.
Each task has one acceptance criterion and one build. "Waits on" names tasks of this document
unless a repository is written. The guide pages and module READMEs a task makes false change in
the task's own commit.

| Id | Phase | State |
| --- | --- | --- |
| 1 | Placement class and key in `NodeOptions`; a node keeps them. Done when: a test records a node with a class and a key and reads both back from the plan. | verified |
| 2 | `Runtime::placement_scope()`, `Recorder::within()`, inner scope wins, explicit options win. Done when: a test records nodes in two nested scopes and outside them and reads the class and key of each. Waits on phase 1. | verified |
| 3 | `NodeFacts`, `DeviceFacts`, `Runtime::topology()`, labels from `RuntimeConfig`. Done when: a test reads the local machine's facts: device count, kinds, memory, the labels it was given. | verified |
| 4 | `PlacementRule`, `PlacementRules` with its checks, the match by class, prefix, key and operation, priority and insertion order. Done when: a table test resolves a set of nodes against a rule set, including two conflicting rules and every refusal. Waits on phases 1 and 3. | verified |
| 5 | `Runtime::set_placement_rules()` between runs; the compile resolves each node once. Done when: a test changes the rules between two runs and sees the second compile place differently; a call during a run is refused. Waits on phases 2 and 4. | verified |
| 6 | Local placement: a scope's buffer on its rule's device; `On(scope)`; `if_absent` for an absent device. Done when: a test on a one-device machine sees a rule for device 1 apply `local`, `fail` and a bounded `wait`; on a two-device machine a scope's buffer and its nodes land on device 1. Waits on phase 5. | verified |
| 7 | Wire version 4: `HELLO` with operating system, devices and labels; `TASK_DISPATCH` with a device; `--label` and `SR_WORKER_LABELS`. Done when: the golden bytes of every message pass at version 4, and the worker options parser takes three labels from flags and the variable. Waits on phase 3. | verified |
| 8 | The master keeps each worker's facts; `WorkerLoad` names the worker and holds its facts. Done when: a test on `InProcessFabric` reads a worker's name, labels and devices from the load a policy receives, before and after a reconnect. Waits on phase 7. | verified |
| 9 | A worker runs its kernels through its scheduler on the device a dispatch names. Done when: a worker with two devices runs two dispatches on the devices they name; KI-6 and RW-17 close. Waits on phase 7. | verified |
| 10 | `RulePlacement`: the decision a policy returns becomes worker and device, local, wait or fail; a rule's `deadline`. Done when: on `InProcessFabric` a rule pins a class and key to a named worker, its `wait` holds a node until the worker returns, its `fail` ends the run with a `Status` naming the rule. Waits on phases 5, 8 and 9. | verified |
| 11 | Probe: a registered kernel runs a compiled graph on the worker's runtime, and its local fallback runs one inside a master run. Done when: the test answers yes or no for each of the two, and the answer is written in "What a training run over several machines needs". | verified |
| 12 | Probe and, if needed, fix: a local task's write to a shared buffer moves its version. Done when: a test writes a shared buffer from a local task and sees a worker pull the new version. | verified |
| 13 | Measure the TCP transport between two of the owner's machines with `sr bench cluster_transfer`: 4 MiB, 64 MiB and 256 MiB, throughput and latency, with sealed frames and without. Done when: `BENCHMARKS.md` holds the measured numbers with the two machines named. Missing: the run between two machines; the benchmark exists. Waits on phase 10. | building |
| 14 | Worker-to-worker links and a ring all-reduce. Done when: designed only if SushiAI's five-machine measurement shows the master's link bounds the step (RW-14). Waits on SushiAI's LAYERED_EXECUTION phase 8. | planned |
| 15 | A node's determinism class: `NodeOptions::determinism` (`Unstated`, `Bitwise`, `Tolerant`, `Cosmetic`), kept in the node and reported by `PlanNode`; the runtime carries it and decides nothing by it. Ruled by the owner on 2026-10-24, for SushiBLAS's `IndexOps` and SushiEngine's nodes. Done when: a test records a node with `Bitwise` and one without and reads `Bitwise` and `Unstated` back from the plan. | verified |
| 16 | Device-driven iteration count | verified |
| 17 | Fixed-order deterministic reductions | built |
| 18 | Sub-range ordering at the region boundary | verified |
| 19 | Asynchronous step | verified |
| 20 | Dependency tracking on every overload | verified |
| 21 | Late-bound base offset | verified |
| 22 | Teardown of a thread that outlives its runtime | verified |
| 23 | A node label on the ordinary `add()` overloads | verified |
| 24 | A multi-colour (or persistent-kernel) dispatch node | planned |
| 25 | Run placement: a client RunPlacementPolicy answers Host or Device per blocking run of a Graph or DynamicGraph; Host runs the steps through HostStepRun and Node::run_on_host(), RUN_PLACEMENT.md. Done when: a small test sees no policy keep today's layer, a Host answer run as ExecutionLayer::Host with the bytes of the engine's run, and a refused plan stay on the device | verified |
| 26 | Plan reuse for a recording of equal shape (PLAN_REUSE.md). Done when: a cleared and re-recorded graph of equal shape runs the new work without a compile, and one of another shape compiles. | verified |
| 27 | The layer copies a buffer's bytes through HostAccess and never by address: a worker keeps device memory for queue kernels and pinned memory for host kernels, within a budget per space (DISTRIBUTED_MEMORY.md). Done when: SushiAI's Medium_ClusterRun passes 50 runs in a row under sa test -j 5, and B-135 closes. | built |
| 28 | The master moves bytes only for a task in flight, on the instances of its node's device, holds an updated buffer until its task ends, and shares device buffers. Done when: the regression tests of buffer_exchange, offload_coordination and distributed that name these faults pass. Waits on phase 27. | verified |
| 29 | A job asks for every input it lacks before it waits for the first, so its pulls overlap. Done when: a test sees both requests of a two-input job sent before either answer. Waits on phase 27. | verified |
| 30 | A worker pulls the inputs of the jobs it has queued while a batch runs. Done when: a test sees the pull of a queued job end before the running batch does, and a benchmark over TCP gives both times. Waits on phases 13 and 29. | planned |
| 31 | Every frame after the handshake is sealed, and a frame that was altered, dropped or repeated ends the connection (LINK_SECURITY.md). Done when: a relay between the two ends of a TCP link does each of the three, the connection ends each time, and B-18 closes. | verified |
| 32 | The handshake runs in the link, and connections that have not proved the secret have a cap of their own below max_peers and a deadline (LINK_SECURITY.md). Done when: a test fills the cap with silent connections and a worker still joins, and B-19 closes. Comes before phase 31, which needs its keys. | verified |
| 33 | A part pulls only the ranges of an operand it reads. Done when: a test counts the bytes a part's worker asked for and finds the size of its ranges. Waits on phase 13. | planned |
| 34 | The end of a task on a worker wakes one idle scheduler thread from its 100 us pause, which on Windows lasts until the timer tick. The nodes a run releases on this machine wake none ([REPLAY_COST_MODEL.md](../GRAPH_REPLAY/REPLAY_COST_MODEL.md#windows)). Done when: the `latency` of `cluster_transfer` is under 1 ms at the median on a quiet Windows machine, and no layer-0 row of `graph_runtimes` moves past the gap between two runs of one build. | verified |

Phase 13 is a measurement and comes after the labels and the rules, as the owner ordered on
2026-10-20: it is taken once the placement it is measured under exists.

Phases 1 and 3, then 11 and 12, have
disjoint files and could share a wave.

### Work

<!-- work:begin -->
- [2026_10_24_LAYERED_EXECUTION](../../agent/2026_10_24_LAYERED_EXECUTION/PLAN.md): 15, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13
<!-- work:end -->

## Open questions

- Does the plan run inline or in waves? The owner chooses.
- Phases 11 and 12 are probes: the answers are written in "What a training run over several machines
  needs".
