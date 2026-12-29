# execution

The runtime context, the execution engine and the in-order chain that run a compiled graph.
The module is internal: its headers are for the other modules of the library and are not installed.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

## chain_plan.hpp

### classify_chain

The form that takes a RuntimeContext wraps the context's allocator in `USMPlacementMemory` and calls
the form that takes a `PlacementMemory` and a coordinator flag, which holds the rules below. A test
passes `InMemoryPlacementMemory`, so the classification needs no device.

Any doubt leaves the plan on the scheduler. classify_chain() refuses the chain for native host work,
a node the installed coordinator acts on, a node the partitioner cut into parts, a node with no USM
region, a region this context did not allocate, two devices, or a stated device that
`placement_of()` refuses, which the scheduler then reports. A chained node runs on the device
`placement_of()` gives it, so a stated device that `placement_of()` accepts wins on the chain as
it does at dispatch. Two HOST nodes no path orders chain when both bodies promise to submit the same
work at every run (`NodeOptions::submits_fixed_work`). Any other such pair keeps the plan off under
`UnorderedHostWork::Refused`, a static plan's rule; under `InTurnWhenDisjoint`, a composed plan's, it
chains when both name every byte they touch and share none, reads included. A HOST node only kernels
leave unordered does not count (`docs/design/GRAPH_REPLAY/README.md`, "Task bodies the dependencies
leave unordered").

classify_chain() keeps the first reason it refused the chain in `ChainPlan::not_chainable`, a string
literal, and logs it once, at `DEBUG` under `sushiruntime.execution`, where the plan is classified, so a
plan on the scheduler says why. A plan that can chain has none.

With a coordinator installed, it acts on a node in two cases. The node is an offload candidate:
`OffloadState::offloadable` is set, which only the coordinator's prepare() does, when the engine
prepares the plan, for a node it has a worker and shared buffers for. Or the node runs locally and
the coordinator records what it wrote: its `OffloadState` holds a `payload` or a `live_writes`
list. Only the scheduler's poller calls `on_local_completion()`, and the chain has no poller, so a
chained node would leave the version of a shared buffer it wrote where it was.

The operation a node names does not decide. With no coordinator installed a named node is chained
like an unnamed one, and so is a node the installed coordinator keeps nothing for.

## chain_replay.hpp

`ChainReplay`, `prepare_replay()`, `prepare_launch_steps()`, `replay_refusal()`, `replays_on()` and
`records_graphs()` replay a chained plan as one recorded command graph per step, or per launch of
several steps, and keep, refresh, record again or give up the recordings of a reused plan;
[their page](source/chain_replay.md) records why they behave as they do.

## chain_dag.hpp, lane_plan.hpp, lane_planner.hpp and the planners

`ChainDag` holds a chained plan's dependencies by position, and a `LanePlanner` lays its nodes out on
lanes as a `LanePlan`: `SingleLanePlanner`, `EveryEdgePlanner`, `CostedLanePlanner`, which schedules
by the device's replay costs, and `FixedLanePlanner`, which schedules on a lane count it is given.
`plan_on_lanes()` keeps only the edges that nothing else orders.
[Their page](source/lane_planning.md) records the rules.

## replay_price.hpp

`replay_price_ns()` predicts one step of a lane plan from the device's replay costs, and
`with_cheapest_ends()` adds an idle kernel before the roots, after the sinks or both where the
prediction falls ([the lane planning page](source/lane_planning.md)).

## lane_race.hpp, drift_watch.hpp and raced_steps.hpp

`LaneRace` orders a race between a plan's candidate recordings: one untimed submission of each,
then rounds that time one burst of each in a drawn order, and the lowest median wins. `DriftWatch`
says when a winner has changed speed since it won. `RacedSteps` is the `RecordedSteps` that runs
those turns on the plan's own steps, records each candidate at its first turn, keeps only the winner
once the race is decided, and races again when the winner drifts
([the lane planning page](source/lane_planning.md)).

## replay_costs.hpp, replay_cost_source.hpp and node_cost_source.hpp

`ReplayCosts` holds the terms of a device's replay cost; a `ReplayCostSource` gives them for a
queue's device, and a `NodeCostSource` gives each node's own time. `StatedNodeCosts`,
`WaveNodeCosts` and `LedgerNodeCosts` are the node cost sources a planner is built with;
the runtime context's `replay_costs()` probes each device once
([the lane planning page](source/lane_planning.md)).

## chain_run.hpp

### ChainRun

One ChainRun lives for one run. Each submit_step() walks the plan's compiled order and submits every
enabled node with no scheduler hand-off and no polling; the queue's order stands in for the DAG's
edges. finish() is the run's single wait. With device timing on, every submission's event becomes a
NodeEventRecord in the plan's ledger, through the ledger's `record()`, with the device the chain's
queue belongs to and the profiler thread index of the submitting thread. The stage zones are
`chain.submit_step` and `chain.wait`, and `chain.record_events` is the fine zone around the read
of the events. The destructor drains the queue, so a failed run never
leaves work in flight against a plan about to be destroyed. submit_step(), wait() and finish()
return `Result<void>`: each runs its SYCL calls through `Internal::SYCL::translate_exceptions()`
of `modules/foundation/sycl` and returns what was thrown as `KernelFailed`, or as
`AllocationFailed` for refused memory. submit_step() translates one node at a time and names the
node in the error through `Internal::Scheduler::name_failure()`, as the scheduler does for a
node it dispatches.

The constructor clears the plan's `pending_events`, and the destructor of a run that never
reached finish() drains the queue with `wait_and_throw()` and logs what it held. A run that
failed therefore leaves the next run on the same plan neither its event records nor its
asynchronous errors.

A ChainRun submits straight to a device queue and never calls the engine's submit(), so it marks
itself on the engine: ExecutionEngine::run_in_progress() is true from the constructor until
finish() returns, or until the destructor has drained the queue. The mark is written
once when the run starts and once when it ends; submit_step() does not touch it.

## execution_engine.hpp

### Including the Node definition

CompiledGraph holds sushi_ptr\<Internal::Graph::Node> members and is exported from the DLL (SUSHIRUNTIME_API).
On Windows, exporting a class forces its implicit special members to be instantiated at the class
definition, which requires Node to be complete in execution_engine.hpp; a forward declaration
triggers "member access into incomplete type" under clang. Including the definition keeps the build
valid on Windows and changes nothing on platforms where the class is not exported, such as Linux.

### Including execution/runtime_settings.hpp

worker_pool() returns WorkerPool. runtime_settings.hpp is a leaf header (no SYCL, no runtime
types), so including it in execution_engine.hpp does not create a cycle with runtime_context.hpp,
which includes execution_engine.hpp.

### capture_base_state

execute() consumes a node's in_degree as it releases successors, so a second run needs the original
counts restored first. The caller invokes capture_base_state() once after compile(); rearm() then
restores from the snapshot before every subsequent run. Keeping the snapshot in CompiledGraph, next
to Node, and not in the fluent API is what lets the public API stop reaching into Node's
scheduler-internal fields.

### capture_profiling_state

capture_profiling_state() is shared by capture_base_state() (the static Graph) and DynamicGraph's
commit(), which needs this sizing and the node table whenever it fills all_nodes, once all_nodes
carries its final registration indices. A commit that allows the chain re-arms every node and calls
capture_base_state() instead, so classify_chain() reads the composed baseline (api plumbing README).

### ExecutionEngine::prepare

prepare() is the one call between `TaskGraph::compile()` and the first run of a plan. It takes the
plan and the rules of the placement snapshot the plan compiled against. The default does nothing.
SchedulerExecutionEngine hands `all_nodes` and those rules to the scheduler's offload gate, which
passes them to the installed coordinator's `prepare()`; with none installed no node gets an
offload state. The graph module therefore names no coordinator. A caller that compiles a
`TaskGraph` by hand and wants its nodes offered to a worker calls prepare() itself, before
`classify_chain()`, which reads the mark.

### ExecutionEngine::execute(CompiledGraph&)

execute(CompiledGraph&) does not consume the graph: the engine reads the graph's roots and sentinel
and resets and re-arms its scheduler for the round, but does not take ownership of the nodes. This
is what makes replay possible. The caller keeps one CompiledGraph and runs it many times, resetting
node state between runs. The one-shot rvalue overload delegates to this one.

It returns nothing. The run is already finished when execute() returns, so there is no event
to chain on.

### ExecutionEngine::execute(CompiledGraph&&)

execute(CompiledGraph&&) binds rvalues, as in execute(graph.compile()), and delegates to the
in-place overload. The moved-in graph is destroyed when the call returns, so this is the right entry
point for a single run.

### supports_asynchronous_run

The capability is reported and not assumed, so a strategy that has no meaningful split between
starting and finishing a run (a dry-run engine, a replay engine, a test double) is not forced to
fake one. It is false by default; callers must check before using submit() and complete().

### ExecutionEngine::submit

submit() is the half of execute() that hands work to the scheduler. It does everything execute()
does up to blocking, so the work proceeds on the worker pool while the caller does something else,
such as extracting the previous step's state for a renderer. Every submit() must be paired with
exactly one complete(); until it is, the engine rejects another run and the compiled plan must stay
alive. The graph runs in place and is not consumed. submit() returns `Result<void>`: `InvalidState`
after shutdown() and while another run holds the engine, `InvalidGraph` for a plan with no root.
A refused submit() started nothing, so no complete() follows it.

### ExecutionEngine::complete

complete() is the other half of execute(): it waits for the completion sentinel, drains the pool,
releases the engine for the next run, and returns the first failure of the run as an `Error`,
exactly as execute() would. Once the pool has drained it calls
`DeviceQueueSet::raise_asynchronous_errors()`, so an error SYCL holds for a queue's asynchronous
handler, such as an exception out of a `host_task`, comes back from this run as `KernelFailed`
and does not wait in the queue for a later one. A task's own failure wins over it.
Calling complete() without a matching submit() is a programming error.

### ExecutionEngine::submit_sequence

submit_sequence() takes an ordered list of `SequenceEntry` (a plan, its step count, an optional
`StepPrelude`) and starts it as one pending run, so one step in flight still holds (EXECUTION ruling
24). Before each step the engine calls the entry's prelude, or `CompiledGraph::rearm()` when it has
none. A later step starts once every node of the one before is finalized, one out at a worker
included, with no caller polling: the scheduler's drain call (`TaskScheduler::set_drain_call()`)
starts it on the thread that retired the last task, and on the host engine the last job of the step
does. submit() names no drain call, so the end of a run of one plan steps no sequence. A step on the
same plan cannot start from the sentinel: a device node's poll release, which lowers its successors'
in-degrees, may run after the sentinel (`modules/engine/scheduler/README.md`, "quiescence_"), so a
rearm there would race it. After each step the drain call reads the queues' asynchronous errors
without waiting, as complete() does; a step with one, a failed or a cancelled step ends the sequence,
and no later step starts. A sequence is not timed or observed. The default returns `Unsupported`; an
empty list, an entry of no step or a plan with no root is `InvalidGraph`. `RunSequence`
(`source/run_sequence.hpp`) walks the list for both engines.

### run_finished

run_finished() lets a caller decide whether waiting would block, which is the difference between
overlapping more work and stalling. When no run is in flight it is true and carries no meaning.

### run_in_progress

run_in_progress() answers "does this engine hold a run nobody has collected yet". A driver that
shares the engine with other graphs asks it before it starts a run or touches the engine's
cancellation state, because a pending marker kept per graph cannot see a run another graph started.
It is true inside execute(), from submit() until complete() returns, and while a ChainRun
is alive and unfinished. Between two steps of a multi-step scheduled run, each of which is one
execute(), it is false. The default is false, so engines that keep no such record and test doubles
need not implement it.

### worker_pool

worker_pool() reports the applied count and core placement, which differ from the requested
RuntimeSettings when the range did not fit the machine. The default is an empty pool, so engines
without worker threads and test doubles need not implement it.

### ExecutionEngine::reset_profiling

The default does nothing, so engines that gather no timing and test doubles need not implement it.

### ExecutionEngine::submit_observed and write_run_values

submit_observed() starts a run as submit() does and has the run's observation handed to the observers
of the context when the run's device work completes, on the thread that learns it. The default
calls submit(), so an engine with no observation hands nothing over. write_run_values() writes the
values only the engine sees into the run's period, with or without an observer; the default does
nothing.

### SchedulerExecutionEngine::execute

SchedulerExecutionEngine::execute() injects all root nodes into the persistent scheduler, re-arms the running
flag for this execution round, then blocks on the sentinel's completion promise. It does not
recreate any threads. The graph runs in place and is not consumed.

### SchedulerExecutionEngine::submit

execute() is exactly submit() followed by complete(); the two exist separately so a caller can put
its own work between them. The ExecutionEngine::submit section gives the pairing contract.

### set_rebalancer_enabled

The rebalancer migrates tasks between workers for throughput, but it is a background thread doing
work mid-run and a source of run-to-run nondeterminism. A low-jitter real-time frame or a
deterministic run leaves it off, which is the default; batch throughput may turn it on.
set_rebalancer_enabled() is safe to call between runs.

### SchedulerExecutionEngine::reset_profiling

SchedulerExecutionEngine::reset_profiling() zeroes the scheduler's per-worker time buckets and resets
the plan's event ledger, sizing it to `expected_invocations` per node or the previous run's
high-water mark, whichever is larger, so capture never allocates once a shape has been seen. It
sizes the ledger's pairing slots to the number of devices. The driver calls it only for a run that is
timed. A plan that was never timed holds no ledger rows; after a timed run the ledger stays at its high-water
size, 48 bytes per recorded dispatch, and an untimed run costs one load and a branch.

### collect_profiling

collect_profiling() fills the scratch `RunObservation` the plan keeps, cleared and refilled every run so an
observed run allocates nothing once its vectors have grown, from the plan: the shared node table, the id of the graph that owns the plan, the ledger's
records in node order, one `DeviceClock` per device whose pairing was read, and the drop counts of the
run. The records are not converted: a device record stays on its device's event clock and a host
record on the steady clock, and the pairings let an observer place the first on the second. When the
ledger lost any dispatch it logs one `WARN` under `sushiruntime.execution` naming each cause and its
count, and logs nothing when none was lost.

### SchedulerExecutionEngine::submit_observed and write_run_values

submit_observed() sets a flag the sentinel reads. When the sentinel runs, every record of the run is
already written, since each node completes through the poller before its successors start and the
sentinel follows every leaf. It fills an observation and hands it to the context's observers before it
signals the latch, so a caller that waits late loses nothing, and a failed run hands over nothing. A
plan that does not record timing hands over an observation with the table and no records.

write_run_values() sums the workers' busy, stealing, polling and idle time and writes the sums as the
values `worker.busy`, `worker.stealing`, `worker.polling` and `worker.idle`, then starts the buckets
again so an unobserved run does not report an earlier run's time.

### The calls the context makes of an engine

`begin_idle_change()`, `end_idle_change()`, `install_offload()` and `offload_sink()` are virtual,
so the context holds any engine. The defaults answer an engine with no offload: the idle hold is
`!run_in_progress()`, a coordinator that is not null stops the process, and asking for the sink
stops it too. `SchedulerExecutionEngine` overrides all four.

## The host engine (source/host_execution_engine.hpp)

### HostExecutionEngine

The engine of a host runtime, private to the module: `RuntimeContext::create_host()` builds it and
callers reach it as an `ExecutionEngine`. Each ready node is one job of the `Executor` it was given:
the job runs the node through `Node::run_on_host()` and posts the successors its completion frees,
so the dependencies order what they order and a `SeededExecutor`'s seed orders the rest. A host node
runs its body; a launch runs its `host_form`; `run_on_host()` refuses any other node with
`Unsupported`, which `name_failure()` names. After a failure or a `cancel()` the remaining nodes
are skipped and still release their successors, so the run reaches its sentinel.

`submit()` posts the roots and runs nothing; `complete()` steps the executor on the calling thread
until the sentinel has run and every job has finished. An executor with threads of its own runs jobs
beside it, and the engine keeps the failure, the count and the ledger under one lock. A test that
owns a `SeededExecutor` can step it between the two to replay an interleaving from its seed.
`execute()` is the two in a row. A run that records timing stamps each dispatch from the engine's
`Clock`: submit and start are the reading before the body, end the reading after it.

The devices of a host context are a `DeviceQueueSet` built over an `InMemoryQueueFactory`, and its
memory is host USM. The engine submits nothing to a queue, but a scheduler, a `ChainRun` or a task
body built over the context's parts gets a host queue for each device, a different one per device.

## host_reachable_memory.hpp, host_step_plan.hpp and host_step_run.hpp

`HostReachableMemory` and `host_step_refusal()` say whether a plan's steps may run on the calling
thread ([their page](source/host_step_plan.md)), and `HostStepRun` runs them there
([its page](source/host_step_run.md)).

## launch_budget.hpp

`launch_steps()` says how many steps one launch of a replayed plan runs under a node budget,
`RuntimeSettings::replay_launch_nodes`; [the replay's page](source/chain_replay.md) records the rule.

## offload_host.hpp

### OffloadHost

What an engine that runs offload gives the context: `install_offload()`, `offload_sink()` and the
idle hold of `begin_idle_change()` and `end_idle_change()`. Only `SchedulerExecutionEngine`
implements it, and `RuntimeContext` keeps it beside the engine, set when `create()` builds the
engine. A host context holds none: `runs_offload()` is false, its `offload_sink()` is a
`RefusingOffloadSink`, installing a coordinator stops the process, and a change of placement rules
holds only while no run is in progress. `ExecutionEngine` declares no offload member and no default
that stops the process.

## run_observer_registry.hpp

### RunObserverRegistry

RunObserverRegistry holds the observers a runtime delivers its runs to. It was the observer list inside
`RuntimeContext`'s private state, which only a context built on a device could reach; moved out, the
gate rules run in a test with no device. `TimingGate` lives here and `runtime_context.hpp` includes it, so
callers keep the same name. The list is copied whole on every add and remove, as the section on
`add_run_observer()` below describes.

## runs_in_flight.hpp

### RunsInFlight

RunsInFlight lists the plans whose runs are in flight on one context, and `first_conflict()` answers which
listed plan writes a buffer. It keeps no record of writes of its own: it reads the write regions of the plan's
nodes and skips the copies the coherence planner added and the nodes disabled for the step. The step drivers of
the api module fill it where `K_LISTS_RUNS_IN_FLIGHT` is true, which is a build without `NDEBUG`.

A blocking run is listed with its driving thread, whose own accesses are never a conflict. A submitted run has
no driving thread and counts until its `RunEnd` answers true: a pointer and a function the driver gives, so
the list asks the engine for a step and the batch for a batch, and names neither. With no run listed the
answer costs one atomic load. Otherwise it takes a mutex and searches a sorted list of the plan's writes, built
at the first access of a run.

## runtime_context.hpp

### RuntimeContext(config, provider, distance_model, settings)

Topology discovery and NUMA distances are supplied through injected interfaces. A null `provider`
becomes a HwlocTopologyProvider and a null `distance_model` becomes a HwlocDistanceModel, the
production defaults. Tests pass RemappingTopologyProvider and MatrixDistanceModel to exercise
multi-node logic on single-node hardware.

### settings

The scheduler reads worker count and core placement from settings() at construction, and the
execution engine reads the rebalancer choice. Routing them through the context and not through each
constructor's parameter list keeps one source of truth and stops the signatures growing a parameter
per setting. The settings are fixed at construction.

### install_offload and offload

install_offload() gives the scheduler the Internal::Graph::OffloadCoordinator that may run graph nodes
elsewhere; null removes it. The context shares ownership of the coordinator: it calls stop() on the
one still installed in shutdown() and again when the context is destroyed, and releases it in the
destructor, after the engine has shut down.
A TaskGraph built with a coordinator keeps its raw address and calls it in compile(). The
caller therefore compiles, empties with take_nodes() or destroys every such graph before it
replaces or removes that coordinator; the context cannot see those graphs and checks nothing. The
fluent layer keeps no such graph: PlanCache::build() and RegionComposer::build_region() each build
a TaskGraph, finish it and drop it inside one call.

install_offload() does not refuse a call made while a run is in flight, although
run_in_progress() could tell it. Cluster::attach() and Cluster::detach() stop the installed
coordinator before they call it, so a refusal there would leave a stopped coordinator installed;
the check belongs before that stop, in the distributed module.

offload() returns the installed pointer, or nullptr. A TaskGraph offloads only when it is
constructed with that pointer. With no coordinator installed the context is a single machine;
Distributed::Cluster::attach() is what installs one, after runs_offload() has told it that the
context takes one.
offload_sink() returns the sink a coordinator hands its nodes back to. A coordinator may be bound
to it and started before install_offload() runs, so one that fails to start is never installed and
the coordinator installed before it keeps working.

### set_placement_rules, install_offload and placement

The context publishes one immutable `PlacementSnapshot`: the rules in force (null for none),
whether an offload coordinator is installed, and a generation that rises by one on every
`set_placement_rules()` and every `install_offload()`, including a removal. `placement()` returns
it with one `std::atomic_load`. A compile takes it once, at its start: it resolves each node against
those rules, applies a rule's absent policy itself only when the record says no coordinator is
installed, and keeps the record, so a later change cannot free rules a compiled plan points into.
A plan whose record's generation differs from the generation `placement()` returns now is stale,
so a change that lands while a plan compiles makes the next run compile again, and a coordinator
installed after a compile does too.

A writer builds the next record from the one in force and swaps it in with
`std::atomic_compare_exchange_strong`, so a rule change and a coordinator install on two threads
never publish one generation twice and neither loses the other's field. A reader loads once per
use: `PlacementScope::device()`, a compile and a region commit each see one whole record. A mutex was the alternative; it would cost a lock and an unlock on every scope read
and on the start of every run, where the swap costs the reader one load and the run nothing.

`set_placement_rules()` returns false while a run is in flight, and the refusal is exact against a
run that starts at the same moment. It allocates the new record first, then takes the idle-change
bit of the engine's run marker with one compare-exchange that succeeds only from zero (see "The run
marker"), publishes the record and clears the bit. A run that starts while the bit is held waits for
the publish, so no run sees the swap land inside it. `install_offload()` takes no bit: its
precondition already excludes a run in flight.

`PlanCache::build` hands the coordinator the rules of the record the compile loaded, through
`ExecutionEngine::prepare()`, so the coordinator never reads a set the compile did not stamp. Each
node the coordinator marks keeps that set in its `OffloadState::rules`, so plans compiled under two
sets and run in turn each place their nodes by their own set.

### add_run_observer, remove_run_observer and observe_runs

The context keeps its observers in a `RunObserverRegistry` (`run_observer_registry.hpp`), which holds them as one immutable list behind one atomic shared pointer; the three calls below forward to it, and a test builds a registry of its own. Adding or
removing copies the list under a mutex and publishes the copy, so a run reads one consistent list
without a lock, and a run that is notifying while an observer is removed still holds the list it
began with. `add_run_observer()` returns an id and `remove_run_observer()` takes it; the free function
`observe_runs()` adds an observer and returns the `RunObserverHandle` that removes it, holding the
context weakly so a handle that outlives the context removes nothing. `Runtime::add_run_observer()` and
the parts object of the `profiling` module both go through it. `wants_device_timing()` is true while an
ungated observer is added or a gate is open. Device timing is a per-run choice and not a property of the plan: each run reads the
answer once when it is armed, and `CompiledGraph::profiling` holds that armed value for the run. Adding or
removing an observer rebuilds no plan. The run that starts after `add_run_observer()` is timed and carries
records; an observer added while a run is in flight receives that run with no records and the next one with
records. `notify_run()` hands an observation
to every observer whose gate is open, in the order they were added. The destructor empties the list after the engine is
destroyed.

#### Gated observers

`add_run_observer()` and `observe_runs()` take an optional `TimingGate`, a pointer to a function that
answers whether the observer wants timing now; null means always, which is what the public
`Runtime::add_run_observer()` passes. wants_device_timing() is true while an ungated observer is added,
the gate of any gated one is open, or a plan was partitioned while a profile file is set or sharing is on, and notify_run() skips an observer whose gate is closed. The answer is
still read once, when a run is armed. The profiler parts add their observers behind the gate
`Collector::sources_wanted`, so a session that is paused, or not open, costs the runtime no device timing.
A gate is read again when an observation is delivered: one that has closed since the run was armed receives
nothing.

### set_machine_facts and machine_facts

`Runtime::create()` hands the context the `NodeFacts` of its machine once, after it lists the
devices; `set_machine_facts()` stops the process on a second call. `machine_facts()` returns them,
or null for a context built without a `Runtime`, and a compile and `PlacementScope::device()` read
the targets of the rules against them. A graph holds no facts of its own.

## runtime_settings.hpp

### RuntimeSettings

RuntimeSettings is separate from the hardware filter: it shapes the runtime itself (threads, placement,
background work, the submit funnel), not which devices are selected. Every field defaults to the behaviour a
deterministic simulation wants, because that is the primary workload. A batch consumer opts out of
the parts it does not need. `guard_device_memory` has [a page of its own](source/device_guard.md).

The type lives in the Execution layer and not in API because RuntimeContext and TaskScheduler
consume it, and a lower layer may not depend on a higher one. RuntimeConfig is the public
spelling of this same type.

### worker_count

A runtime inside a game is not the machine's only tenant: it shares it with a main thread, a render
thread, an audio callback, asset I/O and the compositor. Taking every core means the host's own
threads are preempted by workers. Naming a smaller count, together with first_core, is how the host
reserves cores for itself.

The count is clamped to K_MAX_WORKER_THREADS.

### first_core

Worker i binds to core (first_core + i), so a host that keeps its own threads on cores 0..3 sets
first_core = 4. The field is ignored under PinPolicy::Float. If the range would run past the
machine's last core the runtime clamps it and logs what it did, instead of pinning to core indices
the OS will silently ignore.

### force_chain

force_chain keeps every chained plan on layer 1 even when its graph called `allow_replay(true)`, so a
replayed run can be compared with the chain on the same graph. It is off by default and does not
touch a plan the scheduler runs.

### replay_lanes

replay_lanes names how a replayed plan's nodes are laid out on lanes: `Costed`, the default, races
the lanes the device's probed costs choose, every edge and one lane on the plan's first steps and
keeps the fastest; `Single` takes the chain's order on one lane; `EveryEdge` keeps every dependency.
It changes the recording and not the bytes a run leaves
([the lane planning page](source/lane_planning.md)).

### replay_lane_count

Under `Costed`, a count other than 0 records a plan wider than one node on at most that many lanes and
starts no race. A lane stays unused when no node would finish earlier on it, and a device whose costs
are unknown gets one lane. A study that asks what a lane count costs sets it; 0, the default, leaves
the count to the cost model and the race.

### replay_race

With replay_race off, a plan is recorded with the candidate the cost model prices lowest and no
other is recorded or timed. It is on by default.

### replay_launch_nodes

A run of a fixed step count replays as many whole steps a launch as fit in replay_launch_nodes nodes,
16 by default. A plan of more than half as many nodes replays one step a launch, however large it is,
and a value of 1 keeps every plan at one.

### replay_unverified_backends

replay_unverified_backends lets a plan replay on any device whose driver records command graphs, also
on a backend no test of the runtime has replayed on, such as HIP and Level Zero. It is off by
default.

### rebalancer

The rebalancer is off by default. It migrates tasks between workers on a 5 ms heartbeat, which
trades run-to-run reproducibility and a low jitter floor for throughput on long batch work. A
simulation frame wants the opposite, and the runtime's primary consumer is a simulation. Throughput
workloads turn it on explicitly.

## Implementation

Why each source file behaves as it does is on [the implementation reference](REFERENCE.md).

## Designs

<!-- designs:begin -->
- [GRAPH_REPLAY](../../../docs/design/GRAPH_REPLAY/README.md): High-node-count simulation graphs (SushiEngine's CONTINUUM and ECS device pipelines) are launch-bound unless replayed as one submission.
<!-- designs:end -->
