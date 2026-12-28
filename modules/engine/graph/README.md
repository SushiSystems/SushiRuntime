# graph

The task graph below the fluent API: nodes, the dependency tracker and the per-step late bindings.
The module is internal: its headers are for the other modules of the library and are not installed.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

## late_bindings.hpp

### LateBindings

The compiled DAG fixes a node's topology and which resources it touches, but a per-frame engine must
vary two things every step without paying a recompile: how many elements the kernel iterates
(entities spawned or destroyed, a changing count of active cells) and whether the node runs at all
(a sleeping island, an LOD-disabled system). Both live in LateBindings, behind a stable shared_ptr
the fluent layer re-points between steps and the scheduler reads when it dispatches the node. A node
with no bindings keeps the compile-time behaviour at the cost of a single null-pointer load.

The fields are atomic only to be free of torn reads. The writes happen on the driver thread at a
step boundary, after the previous step's completion barrier, and the reads happen on a worker after
the task is handed off through the scheduler's acquire/release submit path. That machinery supplies
the happens-before, so relaxed ordering suffices.

### device_count

The `count` field answers "how many elements does the host already know we want". device_count
answers the harder question a producer and consumer chain asks: how many did the device just
produce. A broadphase writes its pair count, and the narrowphase that consumes it must iterate
exactly that many. That number does not exist yet when the step boundary polls the host-side
providers.

The node's kernel reads it on the device, runs at its capacity and returns past the live count, so
no host read happens between nodes (docs/design/GRAPH_REPLAY/README.md §D). It is null on every ordinary
node, and the atomic `count` is used then.

device_count is written once when the task is recorded, before any run, and only read afterwards, so
unlike `enabled` and `count` it needs no atomicity. It may lie in host, shared or device USM; the API
that sets it rejects a planned buffer, which has no address, at the call site.

### base

`count` says how many and `base` says from where. Graph colouring is the case that needs it: each
colour is a contiguous slice of one constraint buffer, and the slices shift every time the
constraint set changes, so a node pinned to a baked offset would need an index-indirection buffer
and an extra load per element to find its own work. `base` is zero for an ordinary node, which then
iterates from the start.

### device_base

device_base is the device-sourced counterpart of base and the companion of device_count: a pass that
computes both a colour's offset and its length on the device should be able to hand over both the
same way. The kernel reads it as it reads device_count, from any memory device_count may lie in. It is
null on every ordinary node, and the atomic `base` is used then.

## node.hpp

### RegionLink

The dynamic region graph splits a node's dependencies into a stable intra-region interior, baked
once when the region compiles, and a recomputable cross-region boundary layer the composer maintains
as neighbouring regions stream in and out. A static-graph node leaves every field at its default and
never reads this layer.

### NodeProfiling

The NodeProfiling fields are written only when the runtime was built with profiling on; otherwise
the dispatch and completion paths never touch them. They are relaxed atomics: each is a monotonic
counter accumulated as steps replay and read once at the run boundary, with no ordering dependency
on other state. A given step's completion is reaped by exactly one worker, but different steps may
be reaped by different workers, so the adds are atomic.

### live_reads and live_writes

A State node rotates which allocation it reads and writes every step, so the fluent layer rewrites
these lists of `GlobalHandle`s before each step and the coordinator resolves handles from them at dispatch. The
compiled plan stays replayable while it follows the swap. Both are null for every ordinary node,
whose fixed handles the coordinator keeps in the payload of the node's OffloadState.

### OffloadState

A node that a coordinator may run elsewhere carries a Internal::Graph::OffloadState behind one pointer;
`modules/engine/task/README.md` describes it. The type and sizeof(Node) do not depend on a build flag, and a node that never offloads never allocates one.

### Node

Node inherits from Task so the scheduler can dispatch it without knowing the DAG layer. Dependency
management is lock-free: in_degree is decremented with acq_rel by EventPolling as predecessors
complete; when it reaches zero the node is pushed to the ready queue. Successors are stored inline
(up to K_MAX_INLINE_SUCCESSORS) and overflow into a lock-free linked list.

### Node::region

The dynamic region graph splits a node's dependencies into a stable intra-region interior and a
recomputable cross-region boundary layer; `region` holds the boundary layer, as the RegionLink
section describes. Each step resets the live in_degree to region.intra_in_degree +
region.boundary_in_degree, so the boundary layer can be re-stitched without disturbing the frozen
interior. The static graph leaves it at its defaults and never reads it.

### is_sentinel

The sentinel delivers run completion (and, on a failed run, the error) through its host_work, so it
must run even after a task exception flips the scheduler into drain-without-executing mode. Skipping
it would leave the completion promise unset and hang execute(). SchedulerExecutionEngine sets the flag when
it wires the sentinel.

### is_planned_step

`engine/coherence` sets `is_planned_step` on every node `splice_plan()` adds: the allocate, copy and
free steps, a copy's record node and the hold, write and leave effects. No add() call registered such
a node, so its `registration_index` names no rule. `CompiledGraph::capture_profiling_state()` leaves it
out of the node table, and neither the scheduler, the chain nor the host engine writes a timing row for
it: each asks `Node::has_timing_row()`, false for the sentinel and for a planned step; the transfer tally counts its copies instead. Without the flag a step reads as node 0 and its
copy time is charged to that node's cost.

### runs_on_abort

A node with `runs_on_abort` set also runs once the run aborts, like the sentinel. Its predecessors
that were skipped count as done. `engine/coherence` sets it on the nodes that take and release a
run's hold on a buffer, so a failed or cancelled run leaves no buffer held.

### io_reads_ and io_writes_

io_reads_ and io_writes_ are retained on every build, not just the distributed one, so the scheduler
can route a kernel submit to the queue whose context actually owns the data; it anchors on a
region's base. USM is pinned to the device and context it was allocated on, and running the kernel
on a sibling device's queue (CPU USM on a CUDA queue, for example) is an illegal cross-context
access. TaskScheduler::execute_task does the routing.

### locality_checked_

The scheduler verifies on a node's first dispatch that all its USM lives on one device context,
because a single kernel cannot touch two non-peer contexts at once. It caches the result in
locality_checked_ so later steps pay nothing. A node is dispatched serially across steps, so a plain
flag needs no synchronisation. Cross-device execution is a concern of phase 6 of `docs/design/SIMULATION_ENGINE_SUBSTRATE_PLAN/`; until then co-location is
the contract this guard enforces.

### placement_ and place_on

A node that names no region gives the scheduler nothing to route by, so place_on() lets its builder
state the device, and a node that states none runs on device 0. A node that names a region a device
owns runs on that owner whatever it states. `modules/engine/scheduler/README.md`, under "Queue
selection", holds the rule, and `Internal::Graph::placement_of()` applies it.

placement_ is a 16-bit field with K_NO_PLACEMENT for "none stated". It sits in the padding between
locality_checked_ and cached_queue_index_, so sizeof(Node) does not grow. place_on() stops the
process through `SR_VERIFY` for an index the field cannot hold; whether the index names a device of
the runtime is checked at the node's first dispatch, where the device count is known.

### cached_queue_index_

cached_queue_index_ is the node's placement, resolved once on its first dispatch, alongside
locality_checked_, by `Internal::Graph::placement_of()`. Later steps route straight to
`DeviceQueueSet::queue(index)`, an indexed read. It is -1 only until that first dispatch. The index
is stable across replay: the device set never changes and the node's anchor buffer and stated
placement are fixed, so it cannot go stale. A node is dispatched serially, so a plain int needs no
synchronisation.

### bindings_

bindings_ is null for an ordinary node, so the scheduler's hot path pays one null-pointer load
before falling through to normal execution. When a dynamic add() overload sets it, the fluent layer
re-points its fields each step: the scheduler reads enabled to decide whether to run the node, and
the kernel reads count for its iteration range. Bindings may change size and enable freely but never
which resources the node touches. That would invalidate the compiled dependency edges and requires a
recompile.

### registration_index

TaskGraph stamps registration_index once at insertion time from a per-graph counter, in call order.
Unlike plan_index, which reflects the compiled plan's position, it reflects registration order.
Every internal node one public add() call creates (a reduction's tile levels, for example) shares
this value. It is zero until the node is registered.

### add_successor

add_successor() fills the inline buffer first. Once the buffer is full it pushes `target`, the node
to enqueue when this one completes, onto the lock-free successor_list through compare_exchange_weak
with release/relaxed ordering. The success ordering is release so the stored pointer is visible to
any thread that reads successor_list with acquire ordering.

### add_successor: slot before count

Each node has a single writer: successors are wired at graph build or step-boundary time, never
concurrently with another add_successor on the same node. That allows publishing the slot before the
count: write inline_successors[idx], then release-store the incremented count. A concurrent reader
in trigger_successors acquire-loads the count and, on seeing idx+1, is guaranteed to also see the
slot write. This closes the window where it read an incremented count but a still-null slot and
silently skipped the successor, a missed in_degree decrement that ends in deadlock. The previous
relaxed fetch_add published the count first, exposing that window.

### arm_in_degree

arm_in_degree() sets in_degree to region.intra_in_degree + region.boundary_in_degree, the count the
scheduler decrements as predecessors complete. The dynamic graph calls it for every node before each
replayed step. It is the equivalent of CompiledGraph::rearm for a plan whose boundary layer is
maintained incrementally and not snapshotted.

### offload

offload() is the mutable entry point for the paths that populate or update offload state. The first
call allocates this node's OffloadState; later calls reuse it.

### offload_state

offload_state() returns a pointer to the offload state, or nullptr if the node has none. A node that
never offloads never allocates one, so the scheduler's offloadable check reads a null return as "not
offloadable" without forcing an allocation.

### on_complete

on_complete() walks the three places a successor can live (the inline array, the lock-free spillover
list and the cross-region boundary vector) and decrements each target's in-degree. A target whose
count reaches zero has no dependencies left and goes to the sink. The decrement is acq_rel so the
freed successor sees every write the predecessors made.

## task_graph.hpp

### The node an add call returns

Every add_\* call returns the node it added, so a builder configures that node directly: its name,
its width, its placement. The reference stays valid while the graph holds the node and, after
compile() or take_nodes(), while the plan or the vector that took it over holds it. A parallel
builder needs the reference, because "the last node added" names one node only while a single thread
adds.

### add_node(work, dependencies, registration)

This overload is for a caller's own SYCL kernels or memory transfers. It hands `work` a
sycl::handler to define the work. `dependencies` are manual events to wait for before starting.

### add_node(work, read_access, write_access, dependencies, registration)

The runtime orders this task by the USM regions it touches: two tasks are serialized only when their
regions overlap, so disjoint sub-ranges of one buffer run in parallel. A region named by a bare
handle covers the whole buffer, the conservative default.

### add_node(work, read_access, write_access, bindings, dependencies, registration)

This overload is the dependency-tracked one plus a per-step control block: the same region ordering
applies, but the node also holds `bindings` so the scheduler can skip it when disabled this step and
the kernel can read its live iteration size. The compiled topology stays fixed; only size and the
enable flag vary per step, so the graph is built once and replayed without recompiling.

### name_last_node

The name reaches the profiler as the `name` of the node's row in the plan's `NodeTable`. It is set after the fact and not
passed to each add_\* overload because two of the fluent launch shapes end in a parameter pack whose
last element is the callable, so a trailing name is not expressible there.

name_last_node() is called during graph description, on the thread that just added the node, so it
needs no synchronisation of its own.

### last_node_added

last_node_added() has a const form for a caller that compares or reads the node, and a non-const
form for a caller that writes on it what the add_\* overload did not take: the fluent layer's
Recorder stamps the name, the operation, the parameters and the width a NodeOptions stated. The
same rule holds as for name_last_node(): the calling thread added the node, and compile() has not
run.

### reserve_registration

reserve_registration() lets an add() shape that registers several internal nodes for one public call
(a reduction's tile levels) reserve one index up front and pass it to each node's add_\* call as
`registration`, so they report the same Node::registration_index. It is safe to call any number of
times; each call returns a distinct value.

An add_\* call accepts only an index this graph issued: one reserve_registration() returned, or one
an earlier node drew. Indices are issued densely from zero, so the test is "below the count issued
so far". Any other index stops the process through `SR_VERIFY`, and the message
names the call, the index and the count. CompiledGraph::capture_profiling_state() sizes the multiplicity vector and the node table
to the largest index plus one, so an index nobody issued could ask for 2^32 elements or collide with
one the graph issues later. K_NO_REGISTRATION, the value that stands for "no node carries an index
yet", is the first case. An issued index may be passed any number of times.

### add_task(meta, read_access, write_access, device_work, fallback_work, ...)

This overload is for kernel-capable tasks that need a real device lambda. The host fallback is still
tracked for CPU-only or library execution paths: `fallback_work` is a lambda executed on the host
queue when host execution is selected. `write_access` lists the memory pointers the operation
overwrites or updates.

### add_task(meta, read_access, write_access, fallback_work, ...)

This is the compatibility overload for host-executed semantic tasks. Kernel-capable tasks should
prefer the overload that also receives device_work. `write_access` lists the memory pointers the
operation overwrites or updates.

### A node whose buffers rotate

For a node that reads one allocation and writes another and swaps the two each step (the rule
of a State), the touched buffers cannot be frozen at compile time. `Node::set_live_io()` gives
such a node the shared `live_reads` and `live_writes` handle lists, which the caller rewrites
before each step; a coordinator's prepare() then marks the node without baking handles and
resolves them from the live lists at dispatch. No add function sets the lists: the node is added
like any other, and its dependency ordering and queue routing use the regions it was added with.

### add_native

add_native() is for host work that touches no device API: gameplay logic, AI, navigation, the CPU
half of a broadphase. The node is ordered by the regions it reads and writes exactly like a kernel
task, but the scheduler runs `work` directly on a worker thread and reports an empty event, so
completion uses the same successor-release path as any other node. By the time the node is
dispatched its predecessor events have completed, so the shared USM it reads is visible.

### compile

compile() links leaf nodes to a sentinel completion node, identifies root nodes (zero in-degree),
and transfers node ownership to the returned CompiledGraph. It does not submit any work to hardware.

compile() is not thread-safe with respect to add_node() and add_task(). All nodes must be inserted
before it is called.

compile() takes an optional `NodeSplice`. When one is given, compile() first takes the nodes in
insertion order, as take_nodes() does, and hands them to the splice, which may add nodes and edges;
`PlanCache` passes one that adds the planned copies of `engine/coherence`. The plan then lists the
nodes in insertion order with the spliced ones last, and a splice error is returned unchanged.

compile() is the stage zone `plan.compile`, and it writes the values `graph.nodes` and `graph.roots` at its end. It logs the nodes it added at `TRACE` and one `DEBUG` line per compile when some regions named no base address.

A graph with no root, or with a cycle behind a root, makes compile() return an
`ErrorCode::InvalidGraph` error in its `Result<CompiledGraph>`. The message gives the node counts
and names one node that cannot run, by its label and registration index.

### take_nodes

take_nodes() drains the insertion stacks and returns the node objects exactly as inserted, without
resolving roots and leaves or wiring a sentinel. The dynamic region graph builds a region's nodes
once with it to obtain a sub-graph whose intra-region edges are already baked (the dependency pass
ran during add_\*), then caches it and stitches only the cross-region boundary on top, so a region
that did not change is never rebuilt. The returned nodes keep their intra edges and carry their
in_degree as the region's own pass left it.

### restart

restart() drops every node a build left recorded and did not compile, empties the candidate stacks,
resets the tracker and sets the registration counter back to zero. The graph then issues the same
registration indices for the same recording as a newly constructed one. No thread may be recording
into the graph while it runs.

### record_blocks_allocated

record_blocks_allocated() returns how many blocks of entry records the graph has allocated since it
was constructed. A second build of the same recording after restart() leaves it unchanged.

## compiled_graph.hpp

### rearm: memory the host writes between executions

Between two executions of one compiled plan the caller may write a Shared or Host USM
allocation that no node of the plan declares as written. Every node of the next execution
observes the bytes written. The caller writes only while no execution of the plan is in flight.

A plan fixes the addresses its kernels receive, not the bytes behind them, so the rule holds on
the scheduler path, on the in-order chain and on a replay, layer 2 of
[`GRAPH_REPLAY.md`](../../../docs/design/GRAPH_REPLAY/README.md): a recorded command graph keeps the
addresses its nodes were submitted with and reads the bytes behind them when it is replayed. A Device allocation is outside the rule, since the host
cannot address it. The write is not a node and the rule adds no ordering; the caller orders it by
writing between executions.

### capture_profiling_state: the node table

capture_base_state() ends in capture_profiling_state(), which sizes `profiling_multiplicities` (how
many internal nodes share each registration index, the row sizes of the ledger) and builds
`node_table`, a `std::shared_ptr<const NodeTable>`. The table has one row per registration index
that some node holds: the label, the operation and the optional `NodeCost` of the first node
registered under the index, whether that node is host-native (host mode and no device work), and the
multiplicity. The plan builds it once, so a run copies no string, and every `RunObservation` of the
plan shares it. A node with no label gets an empty name, and the row also carries the node's `origin`, the caller's own
operation it belongs to, empty when none. The table copies the plan's `label` and `graph_id`, which the
owning graph sets before capture_base_state(); `NodeTable::label()` and `graph_id()` read them.

The plan also keeps one scratch `RunObservation`, cleared and refilled every run, so an observed run
allocates nothing once its vectors have grown.

A `ChainPlan` also holds `not_chainable`, the first reason a plan could not run as a chain, a string literal that is null when it can.

A `ChainPlan` holds what layer 2 recorded for it in one `ReplayRecordings` (`replay_recordings.hpp`):
the recording of one step, the recording of several steps as one launch, why the plan never
replays and whether recording a launch failed. A plan reuse rebinds the plan's nodes to the new
work and calls `mark_rebound()`, which keeps the recordings and the refusal, since the plan is the
same shape, and forgets the failed launch, which failed on the old work. The next replayed run asks
each recording whether it is current through `RecordedSteps::is_current()`, keeps it if so, else
refreshes it through `RecordedSteps::refreshable()` when the recording offers a
`RefreshableSteps` (`refreshable_steps.hpp`), and else drops it with `drop_step()` or
`drop_launch()`; `mark_settled()` ends the rebound state. `was_reused()` stays set until the plan is
composed again, so the next recording knows the plan is reused. `drop()` forgets both recordings and
the failed launch. A recomposition calls `clear()`, which forgets the refusal, the reuse and the
payback account too. `ReplayPayback` (`replay_payback.hpp`) is that account: the time the plan's
recordings took since a reuse last made one stale, and the steps replayed for it. `close()` answers
whether four accounts in a row saved less than they cost
([the replay's page](../execution/source/chain_replay.md#a-recording-that-never-pays)).
`RecordedSteps::statistics()` says how a recording is laid out, and `RunReport::replay` carries it.
Grouping these in one type lets another kind of recording change one header, not the chain plan.

A `CompiledGraph` also holds `profiling`, which says the run in flight dispatches its device nodes on the
profiling queues. Each run sets it once, when the run is armed, from whether the runtime has an observer,
so it is a per-run value and not a property of the plan: no plan goes stale when an observer is added or removed.

## Implementation

The task graph. The headers are in
`include/SushiRuntime/graph/`. This page records why the sources behave as they do; the
source comments state the invariant and point here.

### task_graph.cpp

#### Lock-free construction

`push_node_lock_free()` pushes a node onto three stacks, the lifetime stack and the root and
leaf candidate stacks, in O(1), so graph construction needs no `std::mutex`. The
registration index is stamped before the node is published, so every reader sees a formed
index.

`require_issued()` checks a caller's registration index at the top of each add function, before
the node exists. `push_node_lock_free()` is too late for it: by then the dependency pass has
recorded the node's accesses and may have wired edges to it, and a throw would free the node
under those raw pointers. The check costs one relaxed load and a compare per add call that
passes an index, at graph build; nothing reads it at dispatch.

`registration_counter_` is atomic for the same reason. `add_node()`, `add_task()`,
`add_native()` may be called from several threads at once, so a plain counter would race under
concurrent callers. Pushing a node takes no lock; ordering an access takes the flag of its buffer
for the length of one index lookup (`modules/engine/dependency_tracking/README.md`). `fetch_add`
makes each draw atomic and distinct whoever is calling.

The three add functions hand a node's reads and writes to the tracker together, through
`track_accesses()` and `DependencyTracker::resolve_node()`. The tracker gives the node one position
in the order of nodes before any access resolves, and every edge runs from the lower position to
the higher, so nodes recorded from several threads never form a cycle, whatever order their
accesses reach the buffers in. A node whose access reaches a buffer after a later-placed node's
becomes that node's predecessor: the edge is added to a node already recorded, before compile().

#### Access regions stay on the node

`add_node()` and `add_task()` keep the read and write regions on the node, in every build.
The scheduler uses them to route a KERNEL submit to the queue that owns the USM. Without
them a kernel can run on a device whose context does not own the data, which is a
cross-context illegal access on heterogeneous setups, for example a GPU kernel touching
CPU-context USM.

`add_native()` keeps them as well, for dependency identity. Queue routing is unused for a
native task, which acquires no queue, but the lists stay consistent with every other node
and keep the distributed handle resolution working.

#### Execution mode of a semantic task

`add_task()` decides the mode from capability and explicit intent. KERNEL: a `device_work`
callable is present and the task is not marked host-only with `CUSTOM_HOST`. HOST:
everything else. A `host_work` callable is valid, intentional work and may itself submit
device kernels. The runtime cannot look inside the `std::function`, so choosing host mode is
not an error and must not warn. The only real defect is a task with no executable work at
all; everything else is a deliberate, supported configuration.

#### Distributed offload

The graph decides nothing about offload and names neither a context nor a coordinator.
`compile()` returns nodes with no offload state of its own making. The engine that will run the
plan marks them: `ExecutionEngine::prepare()` of `modules/engine/execution/README.md`, which the
fluent `PlanCache::build()` calls once on each plan it compiles.

The add functions keep nothing for offload beyond `io_reads_` and `io_writes_`, which
`prepare()` reads. The two live lists of a node whose buffers rotate are stored in its
`OffloadState` by `Node::set_live_io()`, which the caller makes after the add. They drive
handle resolution at dispatch, so the node follows the double-buffer swap without recompiling.

#### The last node added

`all_nodes` is a LIFO stack, so its head is the last node pushed. `name_last_node()` is
called during graph description on the thread that just added the node, which is why a
relaxed load is enough: there is no other writer to order against. A caller that kept the
reference its add call returned needs neither accessor; it sets `baked_width` on that reference.

#### compile

`compile()` does not traverse the whole graph to find roots and leaves. It processes only
the nodes tagged as candidates during insertion: a candidate with in-degree zero is a root,
and a candidate with no successor, inline or spilled, is a leaf and gets an edge to the
sentinel.
With a splice, compile() scans every node once for roots and leaves, since the candidates do
not name the nodes and edges the splice adds.

When no root is found, `compile()` drains the tracker before it returns the error. The
`CompiledGraph` and every node it owns are destroyed on that return, but the tracker's access
entries still hold raw task pointers into those nodes. The `TaskGraph` survives a failed
`compile()`, so a later `add_node()` would call `resolve()`, traverse the history and call
`add_dependency()` on freed pointers: a use-after-free write. `reset()` retires the entries
and clears the shard tails, so the next `resolve()` starts from an empty, valid history. The
cycle path resets for the same reason.

A non-empty root set is necessary and not sufficient. A graph can have a valid root and a
disjoint dependency cycle whose nodes never reach in-degree zero. They are never dispatched,
completion never fires, and the run hangs forever on the sentinel. `compile()` therefore
simulates the runtime drain with Kahn's algorithm over a shadow copy of the in-degrees; any
node left unreached sits in such a cycle. The check is O(N+E), paid once at compile and
amortised over every replay of the plan.

The shadow in-degrees are a vector of node and count pairs sorted by node address and searched by
bisection, one allocation per check. The check is skipped when every node is a root. All nodes then
start the drain at in-degree zero, and a successor's shadow count only falls below zero, so no node
is pushed twice and the drain always counts every node: the check could not refuse such a graph,
whatever edges, explicit or boundary, the nodes carry.

#### Entry records

The lifetime and candidate stacks take their `NodeEntry` and `RawNodeEntry` records from two
`RecordBlocks` lists (`record_blocks/record_blocks.hpp`), blocks of 64 records obtained lock-free. A
record is never freed while the graph lives. `compile()`, `take_nodes()` and `restart()` rewind
the lists once the stacks are drained; a drained `NodeEntry` has had its node moved out or
released, so a reused record holds no node. The design is in
[`PLAN_BUILD_COST`](../../../docs/design/PLAN_BUILD_COST/README.md).

#### Untracked regions

An access region with a null base creates no dependency, since no address can order it. The graph
counts each one with a relaxed atomic as nodes are added and logs one `DEBUG` line at compile with
the count, under `sushiruntime.graph`, instead of one line per region.

#### take_nodes

The root and leaf candidate stacks and the tracker history matter only to `compile()`, so
`take_nodes()` drops them and leaves the graph a clean, reusable builder. The lifetime stack
is LIFO, so draining it yields reverse insertion order. The composer re-resolves
dependencies in adoption order and must see the nodes as the caller added them, so the
vector is reversed before it is returned.
