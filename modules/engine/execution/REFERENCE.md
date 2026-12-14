# execution: implementation reference

The sections below are the second part of [the module page](README.md): why each source file of
the module behaves as it does.

## Implementation

The runtime context, the execution engine and the in-order chain path. The headers are in
`include/SushiRuntime/execution/`. This page records why the sources behave as they do; the
source comments state the invariant and point here.

### chain_run.cpp

Why ChainRun keeps its event buffer on the plan and how it reads its events is on
[the chain_run page](source/chain_run.md).

### execution_engine.cpp

#### CompletionLatch

The latch lives once on the engine and is reset, armed and waited on each step without
allocating: the sentinel publishes the outcome under the mutex and notifies, and the caller
waits on the predicate.

A `condition_variable` is the portable primitive that allocates nothing here. C++20's
`atomic::wait` and `std::binary_semaphore` are missing from the C++17 baseline. The mutex is
uncontended in steady state, so the cost is a futex wait and not a `malloc`. The failure
that travels with the outcome is published before `done`, under the same lock, so a waiter
that observes `done` sees a fully written outcome.

`poll()` is how the asynchronous path asks whether waiting would stall it, so a caller can
choose between overlapping more work and settling up.

#### One persistent scheduler

`SchedulerExecutionEngine::Impl` owns a single `TaskScheduler`, started once in the constructor and
stopped exactly once in shutdown. It is not rebuilt per graph execution.
`RuntimeContext::Impl`'s destructor orders shutdown explicitly, so the scheduler is always
stopped before the queues it dispatches onto are torn down.

#### The rebalancer is built but off

The `WorkloadCoordinator` is always constructed, so `set_rebalancer_enabled()` can start it
later without a second construction path. Whether its heartbeat thread runs is the settings'
decision, and the default is off: the 5 ms migration heartbeat costs jitter and
reproducibility, and only a throughput workload gets something for it. `start()` and
`stop()` are idempotent on the coordinator, so toggling is safe; `rebalancer_on` records the
intent for `rebalancer_enabled()` without reaching into the coordinator's state.

#### execute is submit plus complete

`TaskGraph::compile()` builds the DAG and the root list. The engine owns thread
orchestration, the sentinel node, completion signalling and graph cleanup. Those are divided
between `submit()`, which starts, and `complete()`, which waits, and `execute()` composes
the two. Keeping it a composition, not a third copy of the sequence, means the synchronous
and the asynchronous path cannot drift apart: reset before submit and quiesce before
returning hold for both.

The scheduler is re-armed for each round through `arm_for_execution()`; it is not destroyed
and recreated. Completion flows through the one `CompletionLatch`.

#### The non-reentrancy flag

`execute()` shares one latch, one sentinel and one scheduler-arm state, so two concurrent
runs would overwrite each other. `submit()` therefore rejects a concurrent run before it
touches any shared state. It sets the `K_SCHEDULED_RUN` bit of `run_marker` with a
`fetch_or`; if the bit was already set, another run owns the engine, and `submit()` returns
`InvalidState` without clearing the bit, which that run still holds.

The bit is set in `submit()` and cleared by `complete()`, not by a guard scoped to
`submit()`, because the run outlives the function. Both functions hold a
`ScheduledRunRelease`. The one in `submit()` clears the bit only on an early exit, an
exception while wiring or submitting, so a submit that does not finish does not leave the engine
closed for good; on success it is disarmed and ownership passes to `complete()`, whose guard
clears the bit on every exit.

#### The run marker

`run_marker` is a `RunMarker` (`run_marker.hpp`), one `std::atomic<std::uint32_t>`, and `run_in_progress()` is one load of it,
compared with zero once bit 1 is masked off. Bit 0 is the scheduled run. Bit 1, `K_IDLE_CHANGE`,
is held by `begin_idle_change()` for a change no run may see half done, and is no run: it is taken
only from an idle marker, and `submit()` and `begin_chained_run()` that find it in the value their
read-modify-write returned yield until `end_idle_change()` clears it. The check reads that returned
value, so a run pays one branch and no extra atomic. Every live `ChainRun` adds `K_CHAINED_RUN`,
which is 4, through `begin_chained_run()` and takes it off through `end_chained_run()`. A
count is needed because runs nest: a chained run's host node executes on the calling thread
and can start another graph's run, and a second graph can run chained while the first has an
asynchronous step pending. With a single flag the inner run's end would clear the outer
run's mark. The chained count does not block `submit()`, which tests bit 0 alone, so what a
scheduled run may overlap with is unchanged.

The marker is written when a run starts and when it ends. A scheduled run already paid one
atomic exchange and one store for the non-reentrancy flag, and the `fetch_or` and
`fetch_and` replace them one for one. A chained run adds one `fetch_add` and one `fetch_sub`
per `ChainRun`, whatever its step count. Node dispatch reads and writes nothing here. The
writes are `acq_rel` and the load is `acquire`, so a thread that sees a run begin or end
also sees what the writer did before it.

`begin_chained_run()` and `end_chained_run()` are virtual members of `ExecutionEngine` that do
nothing by default, so `ChainRun` marks whatever engine the context holds and names no engine
class. A `ChainedRunMark` (`chained_run_mark.hpp`) holds the mark for a ChainRun and for a
ChainReplay. It is the last member of each, so the destructor's drain runs before the mark is
released, and a constructor that throws after it was taken releases it.

#### The log level of a run

The "Executing graph" line is TRACE, not INFO. A run happens once per replayed step, so in a
million-step `run(n)` an INFO line would emit millions of log records, each with an
`ostringstream`, a timestamp, a lock and a condition-variable notify, and that would undo the
allocation-free latch. TRACE is compiled out in release, where `K_LOG_LEVEL_FLOOR` is `Debug`.

#### The sentinel

The sentinel's `host_work` is wired once. It captures only stable pointers, the engine's
latch and scheduler, so the closure is built the first time a plan runs and reused for every
later step. A recompile produces a fresh sentinel with an empty `host_work`, which wires
again. The run's armed timing flag is read from the plan when the sentinel fires. It also captures the engine
and the plan, for the observation of a run started with `submit_observed()`.

The sentinel is the final node: the DAG dispatches it only once every predecessor's event
has completed. It signals completion directly in C++, not through a SYCL host operation.
AdaptiveCpp does not run a custom-operation callback until its event is waited on, so a
sentinel built on a host task would never fire and `execute()` would block forever.

It waits on the predecessor events first, so device work is flushed before it reports done;
this also drives AdaptiveCpp's queue to completion. Each event is copied, because
AdaptiveCpp's `event::wait()` is non-const and `dependencies` is const.

The empty event it compares against is built once, outside the loop.

The sentinel reads the run outcome before it re-arms, because `arm_for_execution()` clears
the recorded failure (`RunOutcome::clear_failure()`) for the next round. A failed run still drains every node to the sentinel, so
reaching it means the run has quiesced either way.

The sentinel's own `arm_for_execution()` keeps the pool armed through the drain tail. Peers
are still finishing poll bookkeeping for the run's last nodes and must not park in the
middle of it. `complete()` disarms once that has quiesced and the next `submit()` arms
again, so the sentinel's call is not the next round's arming.

#### Order inside submit

The latch is reset, the scheduler armed, and only then are the roots submitted.

The profiling ledger is wired before arming and is null when the plan does not record device
timing.

The dispatch step is advanced in `submit()`, not inside `arm_for_execution()`. The sentinel
also re-arms, to keep the pool spinning through the drain tail, and that call must not
advance the step counter.

The roots go in through one batched injector pass: one lock acquisition and one wake burst per step.

#### complete: drain, then disarm

The sentinel signals the latch from its `host_work`, which runs on a worker thread before
that worker and its peers finish the poll bookkeeping for the run's last nodes.
`complete()` waits for the pool to drain before it returns. The caller may destroy the
`CompiledGraph` the instant `complete()` returns, and a worker still inside
`trigger_successors` or `release` would then touch freed nodes.

After that the run is over and every task has been reaped, so the pool can go back to sleep.
This is the only point where that is safe: the idle wait predicate does not look at the
per-worker deques, and quiescence is what guarantees they are empty. The sentinel re-arms for a next
round that may never come.

The submission guard is still held at that point, so no other thread can start a run between
the disarm and the guard's release, and the next `submit()` arms again before it injects
anything. That exclusion is why the disarm lives in `complete()` and not once per
user-visible run. Parking from anywhere the engine does not hold the guard could disarm a
pool another thread had just armed, and a worker holding queued tasks with no active events
would then park on them.

A multi-step run disarms and re-arms per step. That costs almost nothing in practice: the
next arm follows within microseconds, and a worker parks only if it reaches the top of its
loop inside that window. Workers that do park are woken by the next arm's notify. A tight
batch keeps running and an idle runtime goes to sleep, with no timer and no threshold to
choose.

The flag is released before `complete()` returns a failure, so a failed run leaves the engine
usable. The pool survives a task that fails, and refusing every later run would turn one bad
kernel into a dead runtime.

`run_finished()` answers "has the DAG finished", not "is it safe to destroy the plan". The
pool still has bookkeeping to drain, which `complete()` waits for.

#### Profiling collection

`reset_dispatch_step()` runs once per run, before any step's `arm_for_execution()` draws
from it. The ledger's `reserve()` folds in the last run's true demand per row, so growth
happens outside the poller.

`collect_profiling()` has one capture path: the ledger's records. The names and operations of the
nodes are not read per run: the plan's node table holds them, built once.

The run's stage zones are `run.submit`, `run.wait` with the fine children `run.wait.latch`,
`run.wait.quiesce` and `run.wait.errors`, and the fine zone `run.collect` around the read of the
ledger. complete() returns the failure through `merge_run_failures()`, which keeps a task failure and
logs the queue's asynchronous error at `WARN` when both exist.

#### Definitions that need the complete Node type

`ExecutionEngine::execute(CompiledGraph&&)` and `CompiledGraph::capture_base_state()` are
defined in this file and not in the header. Constructing the local `CompiledGraph`
instantiates its destructor, `sushi_ptr<Node>::~sushi_ptr`, and touching `Node::in_degree`
does the same kind of thing: both need the complete `Node` type. The header only
forward-declares `Node` to stay light, and this translation unit is the one that sees it.

`capture_base_state()` also stamps each node's `plan_index`.

### runtime_context.cpp

#### Settings are immutable

The settings are set once at construction and never changed. The scheduler sizes and places
its worker pool from them, the execution engine reads the rebalancer choice, and the device
set is built with the profiling choice. A SYCL queue carries the profiling property from
creation and is not rebuilt to toggle it. Immutability is what makes the settings safe to
read from worker threads without a lock.

`settings` is the first member of `Impl`, so it is stored before `probe_devices()` builds the
queues and before the `SchedulerExecutionEngine` reads the worker-pool and rebalancer choices.

#### Construction order

`Impl` builds its members in declaration order: the settings, the `Internal::Topology::TopologyView`,
the `Internal::Device::DeviceQueueSet`, the `Internal::Memory::USMAllocator` (from the set's plain queues) and the
`Internal::Observability::TransferCounters`. The topology provider is asked for the core map and the
hardware nodes during that construction and is not kept.

The `SchedulerExecutionEngine` is constructed after all of them, so it receives a context
with every queue available. The scheduler it starts lives as long as the `RuntimeContext`.

#### Destruction order

The order in `~Impl` is load-bearing. `Impl::stop_work()` runs first, and
`RuntimeContext::shutdown()` calls the same function, so an explicit shutdown and the
destructor stop things in one order. It stops the installed offload coordinator while the
pool still runs: the coordinator hands the nodes it holds back to the scheduler, and after
that no late remote completion can touch a scheduler that is being torn down. Then it shuts
the `SchedulerExecutionEngine` down, which joins every worker thread. A context that was shut down
explicitly calls `stop_work()` a second time from its destructor. The seam allows a second
`OffloadCoordinator::stop()` and the engine guards its own shutdown, so `Impl` keeps no flag
for it. `memory_spaces()` holds the host's space and one per device (`source/runtime_memory_spaces.hpp`);
an integrated device names the host's pool and offers at most the host's usable bytes;
`transfer_paths()` holds `SameContextPath`, `PeerPath`, `HostStagedPath` with its staging ring, and
`FilePath` (`source/runtime_transfer_paths.hpp`). The paths copy on each device's out-of-order profiling queue, so a profiled run reads the timestamps of a planned copy's event as it reads a kernel's, and copies still overlap compute; an unprofiled run pays the timestamps of its copies too, which costs less than a second queue per device. Both are built once from the device set. The path list is built with `admit_paths()`: when a path has the `TransferPathID` of a listed one it is logged, `RuntimeTransferPaths::refusal` records the error and `create()` returns it. Every path
reports to the context's `TransferObserverSlot`, whose `TransferPathTally` counts each copy and forwards
it to the observer `install_transfer_observer()` installed, if any. `transfer_cost()` is the profile file's `CostModel` when `RuntimeSettings::device_profile_file`
is set, else the bytes (`source/runtime_transfer_cost.hpp`); `create()` loads it once and refuses
an unreadable file. With the path set and no file, `create()` first measures every device
(`source/runtime_profile_measurement.hpp`) with `DeviceProfileProbe` and two internal probe kernels
(`source/runtime_probe_kernels.hpp`), writes the file by a temporary file and a rename, and prices
by it. `eviction_policy()` is the context's `LogicalTimeEviction`; `partitioning()` its `PartitionSessions` (`source/runtime_partition_parts.hpp`), which opens one `PartitionSession` per graph over a `ProfileStore` of that `CostModel`, with factories that build a `ListSchedulingPartitioner` and a `FloorPartitioner`; with a profile file set, each graph's placement journal sits beside the file (`modules/engine/partition_session/README.md`, "Placement journal"). The registry starts with sharing off, so no graph is partitioned live with or without a profile file, and a registry rebuilt at create keeps the switch. `set_work_sharing()` sets it: `WorkSharing::Time` or `Energy` turns live planning on, `Off` turns it off; the scheduler factory sizes splits from the store's measured part times. Turning it on while the store holds no model, the case with no profile file, runs `measure_runtime_profiles()` with the probe kernels above and seeds the store: each device the probe can time gets its pool, memory bandwidth, base throughput and host links, every kind takes the base throughput, no device has a stated power, and a device the probe cannot time gets no profile and receives no node. A failed measurement is logged and leaves every node whole.
The coherence hook of the composer and of `PlanCache` reads all four from the context, so neither builds its own.

`add_file_space()` takes the lowest id a removed file space left vacant, else the next index, so an
id stays its index in `memory_spaces()` and is the same in every run. `remove_file_space()`, called
when a file-backed buffer is dropped, takes the space off `FilePath` and leaves an empty file space
(capacity 0) under the vacant id, so the 64 ids bound the file-backed buffers alive at once.
`coherence_horizon()` is the `CoherenceHorizon` the step drivers advance after each run.

The destructor then clears the directory's retire observer: the directory is a member and lives
until after the body, so a handle retired in that window would otherwise call the coordinator
`Impl` is about to release. The engine is destroyed
next, which removes any dangling reference to a queue or to another `Impl` member. Only then
is it safe to drain outstanding GPU work, which the `Internal::Device::DeviceQueueSet` does in its own
destructor when `Impl`'s members are destroyed, so every hardware operation has completed
before the SYCL objects it used go out of scope.

`Impl` releases its share of the stopped coordinator after the engine, not when it stops. The
scheduler keeps its address for the offload branch, the poller for the completion call, and a
worker can read it until the engine's shutdown has joined the pool.

The set's destructor logs a late asynchronous device error and continues;
`modules/platform/device/README.md` says why.

#### Queues

FPGAs and custom accelerators often execute better in order or do not support out-of-order
queues natively, so a device that is neither a CPU nor a GPU gets an in-order queue.
A profiling queue is built lazily, on the first timed run, so a
`RunObserver` can read each kernel's device start and end timestamps. The two properties compose, and
the FPGA case keeps its in-order guarantee.

The queues themselves, their lazy build and the NUMA rotation live in
`Internal::Device::DeviceQueueSet`; `modules/platform/device/README.md` describes them. The context
keeps no queue of its own. `devices().queue(i, {false, true})` asks the set for the flavour
`{in_order = false, profiling = true}` and `devices().queue(i, {true, profiling})` for
`{in_order = true, profiling}`. The context builds the set with plain queues only.

`describe_device()` turns each `Internal::Topology::HardwareNode` into a `Internal::Device::DeviceDescriptor`, so
the device module includes no topology header. The node carries the enumerator's id, and
`Internal::Topology::sycl_devices()` maps it back to its SYCL device; a node whose id has no
device behind it fails the probe with `ErrorCode::Unsupported`. A node whose `is_gpu` flag is set becomes
`DeviceKind::GPU` whatever SYCL reports, which keeps `devices().is_gpu()` answering from the flag
discovery recorded. Descriptors are built by walking the node list in order, one per node
with no skips, so a node and its queue share an index.

#### No device at all

An empty device list is reported in `probe_devices()`, where the filter that caused it is
still in hand. Anything later asks for queue 0 and fails with a bad-index error.
That message is true, but it names neither the machine's state nor the filter, and it is the
first thing a player on a machine without a GPU would see. `RuntimeContext::create()` returns
it as `Unsupported`.

`RuntimeContext` has no public constructor. `create()` asks the provider for the devices, builds
the parts and then the engine, all inside one call of `Internal::SYCL::translate_exceptions()`:
a `sycl::exception` from a queue build is `DeviceLost`, any other exception is
`AllocationFailed`, and an empty or failed enumeration is `Unsupported`. The private constructor
takes the finished parts and cannot fail.

#### Profile collector

A context holds the `Internal::Profile::Collector` its zones, values and counters record into; `create()`
and `create_host()` take it last and default to the process-wide one. `profile_collector()` returns it,
and the device set, the allocator and the scheduler record into it.

#### Transfer counters

`transfers`, an `Internal::Observability::TransferCounters`, counts only the explicit transfers the
runtime starts itself: the selective readback in `Buffer::read_range` and `write_range`, and
the distributed path. `RunReport` uses them to say how much the host pulled from and pushed
to the device during a run. Implicit shared-USM page migration by the driver is invisible to
SYCL and is not counted. The atomics are relaxed because the values are
monotonic counters read at a run boundary, with no ordering dependency on other state.

#### USM ownership

`Internal::Memory::USMAllocator` allocates and frees USM and keeps no table of addresses. Each buffer
the context makes is a handle in the table behind `RuntimeContext::handle_ports()` ([parts page](source/runtime_parts.md)), whose
entry records the instance on each memory space and the kind of USM it was allocated as. The
scheduler reads a buffer's device from the space its handle resolves on, and the host-step
planner reads the kind from the residency port, so neither asks SYCL about a pointer.

Memory a caller brings has no kind in the directory. It enters through `borrowed_handles()`,
the `BorrowedIndex`, on the device the caller states.

The owner of an allocation frees it: `memory().release(address, device)` frees against the device
it was allocated on, which `USMAllocationOwner` and the recorder's scratch keep beside the
address. A device the allocator does not hold frees nothing and logs one ERROR.

The directory tells a `Internal::Memory::RetireObserver` about each handle it retires, after its
lock is released. The context installs none; `Distributed::Cluster::attach()` installs its
coordinator there, and `~Impl` clears whatever is installed.

#### Offload coordinator

`install_offload()` hands a `Internal::Graph::OffloadCoordinator` to the engine, which forwards it to
the scheduler's `set_offload_coordinator()`, and keeps the `shared_ptr` whose address
`offload()` returns. The context shares ownership so that the coordinator outlives the
engine's shutdown whatever its installer does with its own reference. Installing another
coordinator, or null, releases the share after the engine holds the new address. The context
never names a concrete coordinator: `modules/extension/distributed/README.md` describes the one the
distributed layer installs. A plan offloads only when the engine prepared it while that
coordinator was installed: `ExecutionEngine::prepare()`, which the fluent `Graph` calls on each
plan it compiles. Part kernels follow the same shape: `install_part_kernels()` co-owns a `PartKernels` and hands its address to the engine's `PartKernelHost` (`part_kernel_host.hpp`), which only `SchedulerExecutionEngine` implements, forwarding to `TaskScheduler::set_part_kernels()`; a host context holds none. `part_kernels()` returns the address, null before any install, and another install, or null, releases the share after the engine holds the new address. A split node that runs with none installed fails with `InvalidArgument`.
