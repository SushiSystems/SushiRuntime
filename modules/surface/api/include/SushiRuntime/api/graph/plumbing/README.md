# api/graph/plumbing

What Graph, Region and DynamicGraph are built from: the classes they derive from or hold. All
four are declared in `SushiRuntime::Detail`, and a consumer includes none of these headers by
path. [The page of api/graph](../README.md) has the classes a consumer names.

| Header | Holds |
| --- | --- |
| `builder_surface.hpp` | BuilderSurface: add(), add_untracked(), add_task(), add_host(), extend(), name(), size(), node_count() and last_rule() |
| `plan_cache.hpp` | PlanCache: the compiled plan of one recorder |
| `step_driver.hpp` | StepDriver: run(), run_for(), run_until(), run_async(), compile(), before_each_step(), cancel(), allow_replay(), set_run_placement_policy() and the step loop |
| `region_composer.hpp` | RegionComposer: the cached sub-graph of each region and the stitched plan |

## builder_surface.hpp

### BuilderSurface

BuilderSurface is the overload set of add() and its siblings, written once for Graph and
Region. Each overload checks its callable, calls one recording member of the builder's Recorder
and returns the builder, so calls chain on the type the caller holds. No overload holds logic of
its own: what a launch does is in `api/detail/emit_launch.hpp`, and what a rule records is in the
Recorder. refusal() returns the recorder's refusal: the first recording a verb of this builder had
refused since its recorder was cleared.

### Argument order

Every call reads in one order: modifier, launch, access, callable, options.

| Part | What it is | Spellings |
| --- | --- | --- |
| modifier | changes how the rule is run | `Dynamic` |
| launch | how many work-items, and their index | a count, `Extent<N>`, `NdRange<N>`; the whole field when a State rule gives none |
| access | the data, and how the kernel gets it | `Reads` and `Writes`, `In`/`Out`/`InOut`, a `State`, `Coupled`, `On` |
| callable | the kernel | a lambda |
| options | what the node states about itself | a `NodeOptions` |

The launch and the access are two independent descriptors, so the launch has one position
whatever the access is, and each launch works with each access:

| Access | count | Extent | NdRange | whole field | Dynamic |
| --- | --- | --- | --- | --- | --- |
| `Reads`, `Writes` | yes | yes | yes | | yes, with a capacity |
| `In`, `Out`, `InOut` | yes | yes | yes | | |
| `State` | yes | yes | yes | yes | yes |
| `Coupled` | yes | yes | yes | yes | |
| none (add_untracked) | yes | yes | yes | | |

Late binding exists for `Reads` and `Writes` (with a capacity) and for `State` only. The capture
(`In`, `Out`, `InOut`) and `Coupled` forms have no Dynamic overload. For a varying size there, use
`Reads` and `Writes` with the pointers captured by hand; for one State, `add_dynamic(Dynamic, state, kernel)`.

### One verb per kind of node

| Verb | Records | Recorder member |
| --- | --- | --- |
| `add(launch, reads, writes, kernel[, options])`, `add(launch, captures..., kernel[, options])` | A tracked kernel | `kernel` |
| `add_rule(state, kernel[, options])`, `add_rule(launch, state, kernel[, options])` | A rule over one `State` | `state_rule` |
| `add_coupled(Coupled(...), kernel[, options])`, `add_coupled(launch, Coupled(...), kernel[, options])` | A rule over several states | `coupled_rule` |
| `add_dynamic(Dynamic, capacity, reads, writes, kernel[, options])`, `add_dynamic(Dynamic, state, kernel[, options])` | A late-bound window | `dynamic_kernel` |
| `add_task(reads, writes, body[, options])` | A body that takes the queue | `task` |
| `add_host(reads, writes, body[, options])` | Host work | `host` |
| `add_untracked(...)` | A kernel with no declared access | `untracked_kernel` |
| `extend(extension)` | What an extension records through `Recorder&` | (none) |

`add` has three templates: the two tracked forms above and `add(reads, writes, kernel)`, whose
kernel takes the `sycl::handler` and is recorded by `raw_kernel`. A wrong argument to `add`
therefore names at most three candidates in the compiler's message. An offload is not a verb:
`NodeOptions::operation` names the operation on any of them.

### Which verb do I call

| The kernel | Call |
| --- | --- |
| steps one field from its previous value | `add_rule(state, kernel)` |
| steps one field and reads others | `add_coupled(Coupled(out, in0, ...), kernel)` |
| does either over part of the field | the same with a launch first: `add_rule(Extent{...}.at(origin), state, kernel)` |
| reads and writes buffers, and should receive their pointers | `add(launch, In(a), Out(b), kernel)` |
| captures its own pointers | `add(launch, Reads(a), Writes(b), kernel)` |
| has a live size or an on/off switch that changes per step | `add_dynamic(sized(...), capacity, Reads(a), Writes(b), kernel)` or `add_dynamic(sized(...), state, kernel)` |
| may run on another machine | any verb, with `NodeOptions::operation` set to `"name"_op` |
| drives the sycl::handler itself | `add(Reads(a), Writes(b), kernel)` |
| submits several command groups, or calls a library that takes the queue | `add_task(Reads(a), Writes(b), body)` |
| is host C++ and submits no device work | `add_host(Reads(a), Writes(b), body)` |
| shares no data with any other rule | `add_untracked(launch, kernel)`, with `On(buffer)` when the buffer is not on device 0 |
| is recorded by a library through the Recorder | `extend(extension)` |

In/Out/InOut is the form to prefer for buffers: the data is named once, and the pointers the
kernel receives are the ones the runtime orders by. With Reads and Writes the kernel captures its
pointers by hand, and the two lists can get out of step.

### A wrong callable

A callable whose signature does not fit fails one `static_assert` in
`api/detail/callable_checks.hpp`. Its text states the signature the call expects, and it is the
only error: the overload does not instantiate the recording call after a failed check. The
overloads are selected by the launch and the access alone, so a mistyped callable does not
empty the overload set.

### add(launch, Reads, Writes, kernel)

The kernel captures raw USM pointers, and Reads(...) and Writes(...) tell the dependency tracker
which Buffers, States or regions those pointers belong to. A count calls `kernel(i)`, an Extent calls
`kernel(sycl::id<N>)` with the origin added, and an NdRange calls `kernel(sycl::nd_item<N>)` or
`kernel(sycl::nd_item<N>, sycl::id<N>)`.

A count also takes a range kernel, `kernel(begin, end, sycl::handler&)`, which drives the handler over
[0, n) itself. That is the form for a kernel the per-element shape cannot express while its
regions still order it.

### add(Reads, Writes, raw_kernel)

`kernel(sycl::handler&)` owns the whole command group (its own parallel_for, local accessors, a
memcpy) while the declared regions still order it. It has no launch because the runtime submits
none. The shaped overloads are the better choice wherever one fits, since they cannot get the
launch geometry and the declared data out of step.

### add(launch, In/Out/InOut..., kernel)

The caller passes the buffers a kernel touches as In(buf), Out(buf) or InOut(buf). The runtime
registers the reads and writes and hands `kernel` the raw element pointers, in argument order, after
the index. A count, an Extent and an NdRange all take this form.

The first capture is a parameter of its own, which guarantees at least one. The rest is one
trailing pack so that the compiler can deduce it: it ends in the callable, or in the callable and
a NodeOptions, and the elements before the callable are further captures. add() splits the pack,
checks that everything before the callable is a capture, and the call site reads
`In(a), Out(c), kernel` or `In(a), Out(c), kernel, options`. The options must be written as a
`NodeOptions` object there, because a braced list cannot be deduced into a pack.

### add_rule(state, kernel)

This is the canonical stepped rule: it reads the State's current field and writes its next field,
and the dependency tracker keys on those two buffers. The runtime supplies the current and next
pointers to `kernel` at execution time, so under run(n) the same compiled node follows the
double-buffer swap with no recompilation. A State takes exactly one update rule per step.

### add_rule(launch, state, kernel)

The launch form runs the same rule over a count, an Extent or an NdRange: a prefix of the field,
a sub-box for boundary or halo handling, or a tiled launch. `kernel` receives the launch's index
before the two pointers.

The launch is compared with the State when the rule is added. A launch that reaches past the
State is refused with `InvalidGraph`, naming the rule, the launch with its origin and
the State's size; `api/detail/README.md` says what "reaches" means for each launch.

### add_coupled(Coupled, kernel) and add_coupled(launch, Coupled, kernel)

A coupled rule writes the next field of one State from its own current field and the current
field of one or more others. It is the building block for coupled systems such as
reaction-diffusion with several species. All reads see the previous step's data (a Jacobi
update): every State advances only after all of a step's kernels have run. Each field takes
exactly one update rule per step.

The whole-field form iterates the size of the State written, and add() refuses the rule with
`InvalidGraph` when a State read is smaller than that. The launch form compares the launch with
every State named.

### add_dynamic(Dynamic, capacity, Reads, Writes, kernel)

The rule is compiled once, and the Dynamic built from when() and sized() lets its iteration size
and whether it runs vary every step with no recompile. The buffers are allocated for `capacity`
elements; sized() iterates the live count each step, and when() can skip the rule.

sized_from_device() takes the count from a slot a predecessor kernel wrote instead of from the
host, which is what lets a produce-then-consume chain (broadphase to narrowphase to solver) run in
one composition with no worst-case launch width. The counter is registered as one of this rule's
reads, so the producer is ordered before it.

based_at() and based_at_device() move where the rule starts, for a slice whose offset shifts
between steps, such as a graph colour. The callable still receives absolute indices, and the
window must fit the capacity: one that does not fails the run.

### add_dynamic(Dynamic, state, kernel)

This is the late-bound form of add_rule(state, kernel). The State's full allocation is the capacity;
sized() iterates a prefix of it (a changing number of active cells, for example), and when() can
skip the step's kernel. The double-buffer swap is followed as in the static form.

The State still advances (swaps current and next) on a step its when() disabled, so a skipped
step leaves the un-written next field current. This overload suits size variation; sleeping a
field across steps belongs to the streaming layer, not to when().

### add_untracked(launch, kernel)

add_untracked() records no read or write region: the rule is both a root and a leaf, ordered
against nothing. That is correct for self-contained work (seeding a buffer no other rule of this
graph reads, a benchmark kernel) and wrong the moment another rule shares data with it. Whenever
ordering matters, name the data and use a tracked verb.

The launch is a count, an Extent or an NdRange, and the kernel receives the same index as in
add(). A count also takes a range kernel, and add_untracked(kernel) takes a raw kernel.

### add_untracked(launch, On, kernel)

The runtime places a rule on the device that owns the first region it writes. An untracked rule
names no region, so it states its device: On(buffer) and On(state) name the device of a handle
and watch the handle, On(DeviceIndex) names a device. Without an On the rule runs on device 0,
where Runtime::buffer() and Runtime::state() allocate by default. An On that names a device the
runtime does not have is a rule the caller broke and stops the process through `SR_VERIFY`, with
the message Runtime::buffer() gives for the same index.

### add_task(Reads, Writes, body)

A raw kernel is one command group: the runtime calls `queue.submit()` and hands `kernel` the handler.
A task body is handed the queue itself, `kernel(sycl::queue&, const std::vector<sycl::event>&)`, so
it may submit any number of command groups, or pass the queue to a library that submits its own.
It is the form a domain library records an operation with, and what `Recorder::task` records.

The body waits for nothing and returns the event that ends its work; the runtime releases the
node's successors when that event completes. The queue belongs to the device that owns the
regions the node names. The body orders its own submissions: on the scheduler the queue is out of
order, so a second command group that reads what the first wrote calls `depends_on()` with the
first one's event. The events the body is handed are those its node must run after, and a body
passes them to the first command group it submits. A node the Recorder records has none, because
its order comes from its regions.

The node is ordered by Reads and Writes like any other, runs once per step, and is taken by the
chain layer as a kernel is.

### add_host(Reads, Writes, body)

add_host(Reads, Writes, body) is for host C++ that submits no device work: gameplay logic, AI,
navigation, the CPU half of a broadphase. The caller names the data it touches so the tracker
orders it against the rest of the graph; the runtime then runs `kernel` on a worker thread, with no
SYCL queue submission, and releases its successors through the same path as any kernel. The
shared USM it reads is visible because the task runs only after its predecessors complete.

### add_host(body)

add_host(body) is the dependency-free form: with no Reads or Writes the task is both a root and a
leaf, so it is for self-contained host work (telemetry, a per-step callback) that needs no
ordering against other tasks.

### extend

extend(extension) calls `extension(Recorder&)` once, when it is called, and the nodes the
extension records form one rule. It is how a library that records through the public Recorder
joins a chain: an `extend()` call follows an `add()` and is followed by `name()`.
The extension runs once, inside the extend() call, and never when a plan is built: what it
records is replayed like any other rule. A body that needs the queue is recorded with
`Recorder::task`. An extension that records nothing adds no rule, so a name() chained onto it
names the rule before it.

### name

Without a name a node reports as "unnamed_task" in the plan's node table and in its spans, which makes a profile of
a real graph a list of identical labels. Chaining name() onto any add() names the rule that call
added:

```cpp
sim.add(n, Reads(a), Writes(b), integrate).name("integrate");
```

name() names a rule, and `NodeOptions::name` names one node. A rule recorded by one add() call
has one node, so either spelling names it. An extension records several nodes into one rule, and
there the two differ: name() gives all of them one label and `NodeOptions::name` tells them apart.

name() copies the label, so a temporary string is a valid argument. Every node of the rule that
stated no name of its own reports the rule's name. An empty label returns the rule to the default
name, and so does a null `const char*`.

## plan_cache.hpp

### PlanCache

PlanCache holds the plan compiled from one recorder. It is stale until the first build, whenever the recorder's generation() differs from the one the
plan was built at, whenever the context's placement generation differs from the one the plan was
compiled under, and whenever its copy plan is not steady or covers a buffer the host wrote since. stale() therefore takes the ContextHandle beside the recorder; it is defined in
`source/plan_cache.cpp`, since the header cannot see the context. The plan and the list of its recorded nodes sit behind one pointer to
`Detail::PlanCacheState`, which `source/plan_cache.cpp` defines; the pointer is null until the
first build. compiled_plan() is protected because the test seams of the owning Graph read it; it
returns a `Detail::Plan*`, which `engine_handles/plan_access.hpp` turns into the engine's type. It
keeps one registration index per rule. compile_count(), reuse_count() and coherence_plan_count() are its public members. The source of a move has no plan, is
stale, and counts zero compiles, reuses and coherence plans; each side keeps its own backing `TaskGraph`.

### build

build() first tries to keep the plan (see Reuse). Otherwise it calls `TaskGraph::restart()` on the one backing graph the cache owns, which issues the indices a new graph would, replays the recorder onto it, compiles it, hands the plan to `ExecutionEngine::prepare()` and caches it. Its compile places the nodes through the `GraphPartition` the cache keeps across builds, so the same problem keeps its answer and a horizon that put another plan in force makes the plan stale, as `coherence_replan_due()` does for a `DynamicGraph`. The compile then calls `plan_region_coherence()`, the composer's hook, through a `TaskGraph::NodeSplice`; the plan state keeps the `CopyPlan`, a steady
one replays with no planner call and one that is not steady makes the plan stale. A `HostWriteWatch` (`source/host_write_watch.hpp`) over the plan's buffers, armed at the build, makes it stale after a host write to one of them, by the marks `platform/memory`'s README describes. During the replay it resolves every node once against
the rules in force and stores the winning position in the node's `placement_rule`; the plan state
also keeps a share of the rule set, so a later `set_placement_rules()` cannot free what a compiled
plan was resolved against. `describe_plan()` reports the position as `PlanNode::placement_rule`.
The compiled plan snapshots its own replay baseline (in-degrees) so the fluent layer never touches Node's scheduler-internal state. compile() drains its builder, and the next build restarts it.

### Reuse

A build keeps each node's `Detail::NodeShape` and each rule's name. build() compares the recorder with them first; a State rule's regions are read into lists the cache keeps, so an equal recording allocates nothing. On equality each node takes the new work, controls and live fields through `rebind_described_node()`, the plan is rearmed, `ExecutionEngine::prepare()` and `classify_chain()` run again (the new classification has no recorded step) and reuse_count() rises. A declared split is part of the shape: an equal split is reused, and one that differs in any field means a build. A recording reaches reuse after `recorder().clear()` or `Graph::clear()`; `discard()`, which the second calls, frees each node's work (`release_described_work()`) and leaves the plan stale. The rule is docs/design/LAYERED_EXECUTION/PLAN_REUSE.md.

### describe_plan

describe_plan() fills a PlanView from the cached plan. The plan lists its nodes in its own order,
so build() keeps the nodes in recording order, each with the position of its rule, in
`recorded_`. The predecessor count is the in-degree the plan snapshot at build, which a run does
not change.

### rearm

rearm() restores the cached plan's per-run state so it can run again. The scheduler
re-arms itself; rearm() resets the DAG-side state a previous run consumed, which
CompiledGraph owns next to the Node definition.

### Identity, label and rebuild reason

PlanCache holds the identity of its graph (`Detail::GraphId`, taken at construction and kept across a move)
and the label `set_label()` stored. build() copies both into the plan, which puts them in the node table, and
logs one `DEBUG` line with the reason for the build, from rebuild_reason(), the node count and the
milliseconds. A changed label forces no rebuild. RegionComposer holds the same two and copies them when it
publishes a plan.

### Device timing

A plan does not depend on whether the runtime has an observer. build() always captures the node table, and
each run decides whether it is timed: it reads the runtime's answer once when it is armed and
`CompiledGraph::profiling` holds that value. Adding or removing an observer therefore rebuilds no plan and
makes none stale. build() is the stage zone `plan.build`, with the fine zones `plan.prepare` and
`plan.classify` inside it.

### compiles_

compiles_ counts the times the backing graph has been compiled; a kept plan adds to reuses_ instead. It stays at 1 across a multi-step run of a late-bound graph whose sizes and enable flags change every step.

## step_driver.hpp

### StepDriver

StepDriver is the run surface and the step loop, written once for Graph and DynamicGraph. The
owner derives from StepDriver\<Owner> and befriends it. The driver owns three things: the record of
a pending asynchronous step, the number of the last step it started, and the count of its runs in
flight that cancel() reads.

### What the owner supplies

| Member | Answers |
| --- | --- |
| `run_context()` | The ContextHandle of the runtime whose engine runs the steps |
| `has_work()`, `K_NOTHING_TO_RUN` | Whether anything is recorded, and the error text when nothing is |
| `has_dangling_resource()`, `K_DANGLING_RESOURCE` | Whether a recorded handle was freed, and the error text |
| `plan_is_stale()`, `rebuild_plan()` | Whether the plan must be built, and the build |
| `prepare_run()` | What must happen after the build and before the first step |
| `run_plan()`, `run_steps()`, `run_partition()` | The plan a step runs, the per-step hooks around it, and the `GraphPartition` whose session measures the runs |
| `rearm_plan()` | Restores the plan's per-run state before each step |
| `may_chain()` | Whether the graph allows its steps to run as an in-order chain from the calling thread |
| `node_count()` | The count a report multiplies by the steps run |

### Run entries

Graph and DynamicGraph take every run entry from the driver, so the two cannot differ:

| Entry | Returns | Runs |
| --- | --- | --- |
| `run()`, `run(steps)` | `Result<RunReport>` | One step, or a fixed number of steps |
| `run(reuse)`, `run(steps, reuse)` | `Result<RunReport*>` | The same, into a report the caller owns |
| `run_for(budget)`, `run_for(budget, reuse)` | As `run` | Steps until the budget elapses on the runtime's clock; at least one |
| `run_until(done)`, `run_until(done, reuse)` | As `run` | Steps until `done()` is true |
| `run_async()` | `Result<RunHandle<Owner>>` | One step, without waiting |

Every entry is `noexcept` and returns a `Result`: the report, a pointer to the caller's report, or
the RunHandle. There is one form of each. A caller that cannot go on after a failed run writes
`graph.run().value()`, which stops the process with the error's message.
`tests/surface/api/graph/plumbing/test_step_driver/test_step_driver.cpp` holds the list as `static_assert`s.

No entry throws, also when memory runs out while it builds an Error: every Error of the driver
and of RunHandle is built by Detail::error_without_throwing() of `core/error.hpp`, which returns the
code with an empty message when the text cannot be allocated. run_until() moves its stop test,
so the stop test must be nothrow move constructible, and a `static_assert` says so.

run_for(budget) stops at `now + budget` on the clock the runtime holds: the steady clock, or the
`Clock` a host runtime was given, which a test advances inside a step body. A budget the clock
cannot add to now, such as `std::chrono::hours::max()`, saturates at the clock's last time, and a
budget of zero or less ends at now, so the run is one step.

### guarded

guarded() is where an exception of the plan build or of a step becomes an Error. It calls
Detail::translate_exceptions() of `core/error_translation.hpp` with the code of its phase and
returns a `Result<void>`; `modules/foundation/core/README.md` describes the ladder.

| Thrown | While the plan is built | Once a step may have started |
| --- | --- | --- |
| `std::bad_alloc` | `AllocationFailed` | `AllocationFailed` |
| Any other exception, such as a `sycl::exception` or one a host task throws | `CompileFailed` | `KernelFailed` |

The guarded call may also return a failure of its own. first_failure() picks between the two:
what was thrown, else what was returned.

The engine returns its own failures as `Result<void>` from execute(), submit() and complete(), and
`ChainRun` from submit_step(), wait() and finish(); the driver forwards those with their codes.
What the ladder still catches is thrown by a hook, by the plan build or by SYCL on this thread.

The build phase is plan_is_stale(), rebuild_plan() and prepare_run(). Everything after it is the
step phase, and RunHandle::wait() settles a step through the same ladder, so a throwing host
task is `KernelFailed` from run() and from wait() alike. The try blocks surround the whole
loop, not one step.

### entry_refusal

entry_refusal() answers before anything touches the plan, with a `std::optional<Error>`: the
refusal, or nothing when a run may start. It reads the engine's run marker once, so a run entry
costs one atomic load here whatever its step count. A graph whose recorder refused a
recording returns that refusal first, whatever else is true of it: the refused rule may be the
only one, and "nothing to run" would hide the reason. A DynamicGraph returns the refusal of the
region with the lowest key that has one. A graph with nothing recorded is `InvalidGraph`. A graph
with a pending asynchronous step is `InvalidState`: a synchronous run re-arms every node's
in-degree, and doing that while the workers walk the DAG would rewrite the scheduling state under
them. A graph whose recorded handle was freed is `DanglingResource`.

A runtime has one engine, so at most one run is in flight on it. While the engine reports a run in
progress, every run entry of every graph on that runtime is `InvalidState`: another graph's
pending run_async() step, another graph's blocking run on another thread, or a run started from
inside a task of a run. The caller settles the run in flight first, by letting its blocking call
return or by waiting on its RunHandle. Without the refusal the second run would clear the first
one's cancellation and, on the chain, submit beside it. The test is
ExecutionEngine::run_in_progress(), one atomic load per run entry and none per step. Between two
steps of a multi-step scheduled run the engine reports no run, so a stop test may still run another
graph.

### compile

compile() does what a run does before its first step and stops there: it asks entry_refusal(),
then builds the plan if it is stale. It returns the recorder's refusal, `InvalidGraph` for a
graph with nothing recorded, `InvalidState` while a run is in flight, `DanglingResource`, or the
failure of the build. A plan that is current is left alone, so compile() followed by run()
builds once, and compile_count() or compose_count() counts that one build. Graph and DynamicGraph
both take it from the driver.

### run(steps)

The graph is compiled on the first run (and after any mutation), then the compiled plan is replayed
for each step: node dependency state is reset, the plan re-executed, and every State advanced to its
next field. Compilation happens at most once per call.

### A failed run and its States

A step advances the States only after it has been checked, so a failed run of one step leaves every
State untouched on both layers. A failed run of several steps has advanced the steps before the
failing one. On the chain, run(steps) submits its steps back to back and waits once, so step k+1
reads what step k wrote only if the States advance between the two submissions. A device fault
recorded by any step of such a run is therefore seen at the end, and by then every step but the
last has advanced. run_for() and run_until() wait and check after every step on both layers.

### run(RunReport&)

run(RunReport&) is the allocation-free form of run(). A fixed-step loop keeps one report alive
and passes it every tick; the report is reset and refilled in place, so after the first run the
per-run vectors are reused and not reallocated:

```cpp
RunReport report;
while (running)
    simulation.run(report);
```

It is identical to run() in every other respect. The steady state is allocation-free; a run observed by an observer allocates the copy of its observation, which the observer
decides how to keep.

### run_async

run_async() is the asynchronous counterpart of run(). The step is handed to the worker pool and the
call returns immediately, so the caller can do work that needs no workers, such as extracting the
previous step's state for a renderer or an audio system, while this one runs, then settle up through
the returned handle:

```cpp
auto step = g.run_async().value();

// The caller is still running: this is the work a frame would overlap.
released.store(true, std::memory_order_release);

const RunReport report = step.wait().value();
```

The block is from `tests/surface/api/graph/test_run_handle.cpp`.

It runs one step only. The multi-step drivers (run(n), run_for, run_until) stay synchronous, because
their per-step host work has to happen between steps and there is nothing for the caller to overlap
with in the middle of a batch. A step is one tick, which is the granularity a frame actually wants.

The handle's destructor waits for the step, and so does the graph's: whichever dies first ends the
step, so the plan is never destroyed underneath the workers. A handle that outlives its graph owns
no step, as the "RunHandle: the owner's address" section describes.

On a DynamicGraph a pending structural change (a region added or dropped) is committed before the
step is submitted, exactly as a synchronous run does.

run_async() returns the handle or the Error that kept the step from starting: the refusals of
entry_refusal(), `Unsupported` from an engine that cannot start a run without blocking, and a build
or submission failure mapped by guarded().

### run_async: pre-step order

run_async() follows the same pre-step order as the synchronous driver: point the State views at
their buffers, clear a previous run's cancellation, reset the ledger of a plan that records device timing, then refresh
the late-bound controls. A different order would make an asynchronous step mean something subtly
different from a synchronous one.

### before_each_step

before_each_step(hook) adds a hook the graph calls before each step it replays, on the thread
that called the run entry: `hook(std::size_t finished_steps)`. It is how a caller feeds a
compiled plan between two replays, by writing a host word a kernel reads or a value a `sized()`
provider returns, and it replaces a list of callbacks a library would keep beside the graph.
Hooks run in the order they were added, before the runtime refreshes the late-bound controls of
the step, so a provider reads what a hook set.

`finished_steps` counts the steps the run entry in progress replayed before this one. It is 0 for
the first step of every run(), run_for() and run_until() call and for a run_async() step, and 7
for the last step of run(8). A caller that counts across runs keeps the count in its hook.

A hook records nothing and changes no plan: the graph compiles once however many hooks it has and
however often they run. A hook must not record on the graph or start a run. An exception a hook
throws ends the run as `KernelFailed` before that step is submitted, and the States have
advanced once per step before it.

A hook may write memory the kernels of the next step read, so a graph that has a hook ends each
step before it calls the hooks of the next. On the chain layer this turns the single wait of
run(steps) into one wait per step, the pace run_for() and run_until() already have; a failed step
then shows at once and not at the end of the run. A graph with no hook pays one emptiness test
per run.

Hooks belong to the graph and stay for its life. Recorder::clear() leaves them, and a move takes
them to the destination and leaves the source with none. Detail::BeforeStepHooks stores them; its
section of `api/detail/README.md` says how.

### cancel

cancel() is safe to call concurrently with a blocking run(), run_for() or run_until() executing on
another thread: the active step drains its remaining tasks without launching new kernels and
returns, the driver stops before the next step, and the resulting RunReport has cancelled set. It
also stops this graph's pending run_async() step, whose report then has cancelled set. Cancellation
is a clean stop, not an error, and cancel() is `noexcept`: the engine sets one atomic flag.

cancel() acts only on the graph it is called on. The engine's flag belongs to the whole runtime, so
the driver counts its own runs in flight, a blocking run from before its cancellation reset until
it returns and an asynchronous step from submission until it is settled, and cancel() does nothing
while the count is zero. cancel() on an idle graph therefore leaves another graph's run alone, and
a cancel() sent before a run starts is not remembered. The count is one atomic that cancel() loads
from any thread; a run entry adds to it once and takes it back once. A cancel() that races the end
of its own run can still reach the engine after the next run on the runtime has started.

### Observers

A run entry hands its observation to the observers of the runtime. A blocking run hands it over at
the end of the run, after the last step; a step started with run_async() hands it over when its device
work completes, from the sentinel, and not when the caller waits. `AsyncRunState::layer` carries the
path that ran the step, so `finish_step()` fills `RunReport::layer` without asking the engine. The
stage zones of the entries are `run.steps`, `run.submit_step` and `run.finish_step`, and every run
writes the counters `run.tasks`, `run.steals`, `transfer.h2d_bytes` and `transfer.d2h_bytes`.

### StepDriver: allow_replay

allow_replay() sits on the driver, so `Graph` and `DynamicGraph` share one setting and one spelling;
target() copies it into `StepTarget::may_replay`, and the step loop replays only a plan that would
run as a chain (`api/graph/README.md`, allow_replay). A move copies the setting to the destination.

### StepDriver: set_run_placement_policy

set_run_placement_policy() gives `Graph` and `DynamicGraph` one `RunPlacementPolicy`, held as a
`std::shared_ptr`; null removes it. target() hands its address to `StepTarget::placement`. A
blocking run with a policy asks it once, before its first step, with the `RunDescription`
`describe_run()` measures from the plan (`source/run_description_builder.hpp`), under the zone
`run.placement`. An answer of `Host` for a plan `host_step_refusal()` accepts runs every step of the
run through `HostStepRun` on the calling thread, by the same step loop as the chain, and the report
names `ExecutionLayer::Host`. Any other answer, and a `Host` answer for a refused plan, which is
logged at `DEBUG`, take the layer the run takes with no policy. run_async() does not ask the
policy. A move takes the policy to the destination
([RUN_PLACEMENT](../../../../../../../../docs/design/LAYERED_EXECUTION/RUN_PLACEMENT.md)).

### StepDriver: moves

The marker of a pending step never moves, and the driver's move operations leave no step pending
on either side. Moving a graph whose step is pending breaks a precondition, so a debug build
asserts. A release build waits for the step in the move, advances the States as wait() would, and
drops the outcome, which is what destroying the handle does. Both graphs are then runnable. The
handle still names the source, and its wait() returns `InvalidState`, because the step it was
given is over.

Copying the marker to the destination, which the defaulted move did, left a destination that
refused every run for good. Leaving the marker behind without waiting would let the destination
re-arm a plan the workers still walk. The driver's move runs before the plan and the recorder
move, so the step ends on an intact graph.

### end_pending_step

end_pending_step() waits for a pending step, checks its faults, advances the States and drops the
outcome. A step that failed is logged at `WARN` by `Detail::log_dropped_outcome()` first, naming the call, so
the dropped outcome is not silent. The move operations call it, and so do ~Graph() and ~DynamicGraph() as their first
statement. Destroying a graph whose step is pending is allowed and asserts nothing: the destructor
returns once the step has run, so the kernels' writes are in the buffers. The call sits in the
derived destructors because ~StepDriver() runs after the plan, the recorder and the regions are
gone.

### settle_async_step

settle_async_step() is what a handle calls to wait, after the handle has checked that its step is
still the one pending. It clears the record and the count of runs in flight before the blocking
call, because the step is over however it ends and the graph must be runnable again; one throwing
kernel must not make the graph refuse every later run. The wait and finish_step() run under
guarded(), and the call returns a `Result<void>`.

### finish_step

finish_step() is the tail of the synchronous loop body plus its report building, split out
because those happen in a different call from the submission. Advancing every State in it, and not
at submit, is what makes an asynchronous step observationally identical to a synchronous one: the
just-written field becomes current only after the step has genuinely finished. `state` is what
run_async() recorded when it submitted the step.

On a DynamicGraph every live region's States advance here, because the driver runs the hooks
aggregated from all of them.

### Offloaded count

`tasks_offloaded_to_network` in a report is the number of dispatches an offload coordinator took
during that run. The scheduler's gate counts them, the count is one field of the engine's
`ExecutionMetrics`, and the report builder subtracts the reading taken before the first step
from the one taken after the last, as it does for the steal counts. The surface names no
coordinator. How many workers are alive is not in the report; `Cluster::statistics()` has it.

### drive: report reset

drive() resets the report before any early return. A caller reusing one report across ticks must
never read the previous run's numbers back out of a run that failed; fill_run_report sets the flag
back on success.

### run_chained

The per-step host work runs between submissions exactly as on the scheduler; it only moves host
pointers and host-set controls, so it never needs the device to have finished (spec §C, layer 1).
`keep_going` is called with the count of submitted steps before each step, and `engine` is consulted
only for cancellation.

Under `AtEnd` a step's States advance at the start of the next iteration, and the last step's after
finish() and take_fault() have returned. Under `EveryStep` each step waits, is checked and then
advances, so the stop test reads the fields the step just wrote. "A failed run and its States"
gives the rule a caller sees.

### async_record_

async_record_ is the driver's record of its pending asynchronous step: a shared
Detail::AsyncStepRecord that holds the number of the pending step, or `K_NO_STEP`. run_async()
writes the number, and settling the handle, moving the graph or destroying it writes `K_NO_STEP`.
async_step_pending() reads it, and it guards the plan against a second run re-arming nodes the
workers are still walking. Every handle of the graph holds the same record, so a handle learns that
its step is over without reading the graph. The record is allocated once per graph, by its first
run_async(); a graph that only runs synchronously allocates none, and a frame loop that calls
run_async() every tick allocates one. async_step_serial_ numbers the steps and skips `K_NO_STEP`
when it wraps.

## region_composer.hpp

### RegionComposer

RegionComposer owns the compiled sub-graph of every region, the cross-region edges per shared
allocation and the stitched plan. commit() receives the changed and the dropped keys and a callable
that returns a region's Recorder, so the composer depends on Recorder alone. Everything it owns
sits behind one pointer to `Detail::RegionComposerState`, which `source/region_composer.cpp`
defines and whose members the sections below describe. compiled_plan() is protected because the
test seam of the owning DynamicGraph reads it.

The composer keeps no answer about device timing. Every plan it publishes lists its nodes and carries the
node table, and each run decides whether it is timed, as a static graph's does.

### add_cross_edge

add_cross_edge() adds one cross-region edge from->to for base b. A node that gains an exported
successor stops being a leaf, so it drops its sentinel link; a node that gains a cross-region
predecessor stops being a root.

### remove_cross_edge

Removing an edge can take away the last exported successor of `from`. An intra-leaf with no
cross-region successor left is a true leaf again, so remove_cross_edge links it back to the
sentinel; the sentinel must wait for it.

### retire_covered

retire_covered() drops from `pins` every interval a later write fully covers, and the pin itself
once nothing of it is left live. A partially overwritten pin stays live, which can add a cross edge
and cannot drop one. The whole boundary layer errs that way, because an extra edge costs
parallelism and a missing one is a data race.

### rewire_base

rewire_base() derives, or derives again, the cross-region edges for one shared allocation. It is
self contained: it first un-wires the base's current edges, then walks the regions touching it in
ascending key order, threading the live writers and the pending readers through so RAW, WAR and WAW
are honoured and read/read stays parallel. Every hazard test compares byte intervals, so two regions
touching disjoint slices of one allocation gain no edge at all. A base whose endpoints include a
torn-down node is un-wired earlier by retire_regions(), while those nodes are still alive; the undo
inside rewire_base() then runs on an empty list and does nothing.

### rewire_base: live writers and pending reads

The live writers are the writes no later region has fully overwritten yet, and the pending reads are
the reads no later region has overwritten yet. Both accumulate and are not replaced wholesale,
because a region that writes one slice does not shadow an earlier writer of a different slice.

### rewire_base: one edge for RAW and WAW

A read-after-write and a write-after-write hazard share a source, an earlier write, and differ only
in what the consumer does with those bytes. One edge per producer and consumer pair therefore covers
both.

### teardown_region

teardown_region() removes a region's contribution to the shared structures: it drops its nodes from
the root set and the sentinel, and unregisters it from the bases it touched, marking each dirty. Its
cross-region edges must already have been undone. It then frees the region's node objects.

### commit: build first, change second

commit() works in two phases. It first builds every dirty live region into local storage with
build_region(), which replays the region's recorder and can throw. Up to that point the only member
it writes is the plan index counter, so a throw from a build leaves the regions, the cross edges,
the roots and the plan as the last commit left them, and the caller repeats the commit once the
recording is repaired. A region built before the one that threw is built again by that commit.
Each built region is stamped. `GraphPartition` (`source/graph_partition.hpp`) then partitions the work nodes of every live region, built and kept, as one `PartitionProblem` in region key then recording order, so the session's report holds the graph-wide plan; the partitioner runs again only when `problem_hash()` changed, and a kept region holding a node the new answer moves or cuts is built again in the same commit. Then
`plan_region_coherence()` (`source/region_coherence.hpp`) adds
the allocate, copy and free nodes of `engine/coherence`, and finish_region() reads its in-degrees,
roots, leaves and boundary summary; a refused plan fails the commit the same way. The hook prices
copies by the context's `transfer_cost()` and evicts by its `eviction_policy()` through
`ResidencyOptions`, so instances stay resident; the region stores the `CopyPlan` and a `HostWriteWatch`, a commit rebuilds
each region whose plan is not steady or whose watch saw a host write, as `coherence_replan_due(context)` reports, and each planned region adds one to `coherence_plan_count()`. `coherence_replan_due(context)` is also true when a horizon's `PartitionSession::rebalance()` put another plan in force for the graph's problem; the commit then rebuilds the regions of the nodes the new answer moves.

The second phase un-wires the allocations of the retired regions (retire_regions()), installs the
built ones (install_region()), wires every dirty allocation again (rewire_base()) and publishes the
plan (publish_plan()). These steps insert into sets and vectors and can throw `std::bad_alloc`
halfway. A RecomposeGuard covers them: when one throws, invalidate_plan() empties the plan's root
list, makes composed() return false and sets `recompose_everything_`. The next commit then builds
every region that is still live, frees all region state, edges and roots together with the old
sentinel (discard_every_region()), and installs and wires the whole graph from nothing.

The composer finds the live regions of that rebuild among the keys it still holds and the dirty
keys it is given, so the caller must pass the dirty and dropped keys of the commit that threw.
DynamicGraph::rebuild_plan() clears its two sets and frees the retired regions only after commit()
returns. Both the old and the new nodes of a dirty region are alive between the two phases.

### commit: cost

Building costs O(nodes of the dirty regions), and wiring costs O(boundary pins of the allocations
those regions and the dropped ones touch). Two steps cover the whole graph at every commit:
renumber_registration_indices() walks every node of every live region and allocates one map per
region, and publish_plan() copies the root list, O(roots). publish_plan() also lists every node again in `plan_.all_nodes` and builds the node table. commit() is the
stage zone `region.commit`. A commit of a composer whose chain is allowed also classifies the plan,
O(nodes + edges), in the fine zone `region.classify`; a commit with the chain off adds nothing.

### commit: the chain

allow_chain() sets whether a commit classifies the composed plan for the in-order chain; it is off until
called. publish_plan() then calls classify_plan(), which re-arms every node from the two-layer
baseline and calls `CompiledGraph::capture_base_state()`. That gives the plan what
`Internal::Execution::classify_chain()` reads, as a static graph's build does: each node's plan index
is its position in `plan_.all_nodes`, and the in-degree baseline counts its intra-region and
cross-region predecessors. The topological order classify_chain() builds over that baseline follows
every edge, inside a region and across regions, and leaves the sentinel out. classify_plan() passes
`UnorderedHostWork::InTurnWhenDisjoint`, so two task bodies no path orders chain when they share no
declared byte (`modules/engine/execution/README.md`). capture_base_state()
also builds the node table, so the plan keeps it whichever way it is published.

A commit with the chain off leaves the plan unclassified and empties a chain an earlier commit
classified, and invalidate_plan() does the same, so the chain's order never names a freed node.
chain_unclassified() is true while the chain is allowed and no commit since has classified the
plan; DynamicGraph composes again at its next run when it is.

Every classification replaces the plan's chain record, so it drops the command graph an earlier
composition recorded, and release_chain() drops it as well; the next replayed run records the new
plan once (`docs/design/GRAPH_REPLAY/README.md`, layer 2).

### commit: undo before free

retire_regions() undoes every cross-region edge on a dirty base while all endpoints are still
alive, so freeing torn-down nodes leaves no dangling pointer in any other node's boundary list.

### commit: registration indices

renumber_registration_indices() groups registration indices by value, not by consecutive run, so
one add() call's local index maps to exactly one global index even if its nodes are not contiguous
in st.nodes.

### RegionState: generation and rule_nodes

build_region() stores the recorder generation it built from, which is_current() compares, and the
last node of each rule, from which registration_of() reads the index that the latest commit wrote.
It also gives each node a plan index from a counter that only rises, so the indices of a composed
plan have gaps; nothing in the composed plan indexes a table by them. A commit that classifies the
plan for the chain stamps every node's position over that index ("commit: the chain").

### RegionComposer: moves

The source of a move holds no state: no region, no plan and no sentinel. commit() creates the
state, with its sentinel, when it finds none, so the source composes again. The target takes the
source's chain setting, and the source keeps its own.

### rearm

rearm() re-arms the live in-degree of every node, and of the sentinel, from the two-layer baseline:
the intra in-degree plus the boundary in-degree. It walks every node of every live region, O(total
nodes) per step. The per-step State and late-binding updaters are not its work; the step driver
runs them from the StepMachinery that DynamicGraph::refresh_updaters() gathers.
