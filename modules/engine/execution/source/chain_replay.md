# chain_replay

**Describes:** `modules/engine/execution/include/SushiRuntime/execution/chain_replay.hpp`, `modules/engine/execution/source/chain_replay.cpp`, `modules/engine/execution/include/SushiRuntime/execution/launch_budget.hpp`, `modules/engine/execution/source/launch_budget.cpp`, `modules/engine/execution/source/explicit_recorded_graph.cpp`, `modules/engine/execution/source/queue_recorded_chain.cpp`, `modules/engine/execution/source/node_recording.cpp`, `modules/engine/execution/source/recording_scope.cpp`, `modules/engine/execution/source/idle_kernel.cpp`, `modules/engine/execution/source/replay_executable.cpp`, `modules/engine/execution/source/window_words.cpp`, `modules/engine/execution/source/recorded_captures.cpp`

Layer 2 of [the GRAPH_REPLAY topic](../../../../docs/design/GRAPH_REPLAY/README.md): a chained plan
recorded once into a command graph and replayed once per step, or several steps per launch. The
[module README](../README.md) links this page.

## ChainReplay

One ChainReplay lives for one run of a plan that `prepare_replay()` recorded.
`submit(steps, before_drain)` calls `RecordedSteps::submit()` once, on the same untimed in-order
queue a ChainRun of the plan uses, and finish() is the run's single wait. A `steps` of 1 replays the
step, `ReplayRecordings::step()`; any other count replays the launch, `ReplayRecordings::launch()`,
and asserts that it exists and runs that many steps a submission. `before_drain` counts the
submissions the run still makes before it waits, this one included; the lane race sizes its bursts by
it ([the lane planning page](lane_planning.md)). The step loop asks for a launch only in a run of a
fixed step count, after `prepare_launch_steps()` returned true, and only while at least a launch's
steps are left, so the run never asks the end predicate about a step ahead of it. A run is never
timed: the step loop sends a timed run to ChainRun, because a replay yields one event and not one per
node. `statistics()` returns what the replayed recording holds, the launch's when the run used it,
and `RunReport::replay` carries it. Like ChainRun it returns `Result<void>` through
`Internal::SYCL::translate_exceptions()`, drains the queue in its destructor when finish() was not
reached, and marks itself on the engine with a `ChainedRunMark`. The zones are `chain.replay` and
`chain.wait`.

A replay that failed may have left the memory a recorded body keeps for itself half written. The
destructor of such a run drops the plan's recordings and refuses the plan, with a line at `WARN`, so
its next runs go through ChainRun until it is compiled or composed again. A fault the step machinery
found, such as a window past its capacity, is no failure of the replay and keeps the recording.

`ReplayExecutable` submits a recording through `execute_graph()` of
`sycl_ext_oneapi_enqueue_functions`, which asks the queue for no event, so steps go back to back. Its
`WindowWords` go first: the enabled flag, count and base of each late-bound node, in one block of
device memory the recorded kernels read. `upload()` gathers the values the step's hooks left, returns
when they are the ones last copied, and else submits one copy to the same in-order queue, so the
replays before it still read the old values. The copy leaves from the next of `K_BLOCKS` host blocks;
the host waits only for the copy that last left that block, a whole ring of uploads behind.

## prepare_replay and replay_refusal

`prepare_replay()` settles once per classification whether a chained plan replays. A plan whose
`ReplayRecordings::step()` is set replays; one whose `ReplayRecordings::refusal()` is set does not;
any other is checked and recorded. `replay_refusal()` walks the chain's order and refuses:

- a task body whose recorder did not promise both `NodeOptions::submits_fixed_work` and
  `NodeOptions::orders_after_dependencies`;
- a node whose `SubmitForm` is `StepBound`.

`replays_on()` admits a device of the CUDA or OpenCL backend, or of the CPU backend SushiSYCL runs
itself, whose driver records graphs. `records_graphs()` answers that second part: the device reports
`aspect::ext_oneapi_limited_graph`, since an OpenCL driver without command buffers refuses every
recording, and the SYCL implementation has `sycl/ext/oneapi/experimental/graph.hpp`, which
AdaptiveCpp has not. `RuntimeSettings::replay_unverified_backends` admits any device whose driver
records graphs. A refusal is kept through `ReplayRecordings::refuse()` and logged at `DEBUG` under
`sushiruntime.execution`, as classify_chain() logs its own.

## Recording

`ExplicitRecordedGraph` records the plan node by node through a private out-of-order queue in
recording mode, so it captures nothing another thread submits. `RecordingScope` puts the queue in
that mode and takes it out again, also when a node throws. For as long, the queue is admitted to the
`DeviceQueueSet`, so `AdvancedControls::device_of()` answers a task body that asks for its device.
`record_node()` submits one node after the events of the nodes the lane plan keeps as its sources,
and the events become the graph's edges; `make_edge` is not called, since it checks for a cycle at
every edge.

A task body submits as many kernels as it likes: each one is recorded, ordered as the body orders it,
and the event the body returns stands for the node in what follows it. A body that recorded nothing
hands on its sources' events, so the order across it holds. A body that returns an error makes the
recording fail.

When the lane plan asks for them, `record_idle_kernel()` records a kernel that does nothing before
the first copy's roots and after the last copy's sinks. A CUDA launch pays for each root and each
sink on the host, and one kernel at each end leaves it one of each
(`docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md`).

Under `ReplayLanes::Costed` a plan wider than one node may be recorded once for each lane candidate
and raced as `RacedSteps`; the first candidate is recorded here, the others at their first turn. The
`chain.lanes` zone covers the planning, `chain.record` the adding and `chain.finalize` the finalize.
A `LateWindow` node is recorded while its `LateBindings::replay_words` points at its three words in
the recording's block of device memory, and the pointer is cleared after it, so layer 1 never lowers
the node to the recorded form.

When the device refuses the explicit recording with a `sycl::exception`, the refusal is logged at
`WARN` and `QueueRecordedChain` records the plan through a private in-order queue, every node
submitted with no event dependency. What a node's own command group throws is not a refusal and
reaches the caller. What either recording or the finalize throws there is logged once at `WARN` and
sets the refusal; the run continues on layer 1.

## prepare_launch_steps

`prepare_launch_steps()` records once per plan `launch_steps()` copies of the chain's order, under
the zone `chain.prepare_launch`, as `prepare_replay()` records one under `chain.prepare`. In the
explicit recording the roots of a copy depend on the sinks of the copy before it, one edge for each
pair. `launch_steps()`, in `launch_budget.cpp`, divides the node budget
`RuntimeSettings::replay_launch_nodes`, 16 by default, by the node count and gives 1 when that is
under two or a node is a `LateWindow`, whose copies would share one set of words. The budget
keeps the edges between copies few: two copies of a plan of eight loose nodes have 64. A recording
that throws is logged once at `WARN` and calls `ReplayRecordings::refuse_launch()`, and the plan's
runs replay one step per launch (`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, phase 18). The
recording is held behind `Internal::Graph::RecordedSteps`, so the graph module owns it without naming
the graph extension (`docs/design/GRAPH_REPLAY/README.md`, "Layer 2: record and replay").

## Reuse: keep, refresh or record again

A plan reuse rebinds the plan's nodes to the new recording's work and calls
`ReplayRecordings::mark_rebound()`; the recordings stay. The next replayed run settles them in
`prepare_replay()`, under the zone `chain.settle`, before it submits. `RecordedCaptures` holds what
each node dispatched when it was recorded: `Node::dispatched_capture()`, the closure's
`CaptureFingerprint` and the pointers its operands are bound to. A recording whose nodes all
dispatch what it holds is current and kept, as it replays the same work.

A recording that is not current is refreshed when it is refreshable, under the zone
`chain.refresh`: every node must keep its kernel type, since a whole-graph update cannot change a
kernel, and the explicit recording records the plan again into a new modifiable graph and calls
`executable_graph::update()` on the finalized one, under the zone `chain.update`, with no finalize.
Otherwise, or when the update throws, the recording is dropped and the run records it again. A
recording is refreshable only when it was finalized with `property::graph::updatable`, which
needs `aspect::ext_oneapi_graph`, and only a plan reused at least once since it was composed is
finalized with it. A node whose fingerprint is unknown, such as a `range_node` or a `raw_node`
whose host code chooses the kernel at submit, is never current, so its plan is recorded again at
each reuse (`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, phase 19).

## A recording that never pays

`ReplayPayback` keeps the account of a plan whose reuses make its recordings stale. It adds the time
of every recording and refresh and the steps replayed since. When a reuse finds a recording that is
not current, the account is closed: the steps are worth what one replayed step saves over submitting
its nodes one by one, `nodes * submit_ns - max(launch_ns, gap_ns + nodes * node_ns)` of the probed
costs, and the account is paid when that covers the recordings. After four unpaid accounts in a row
both recordings are dropped, the refusal is kept, and the plan runs on layer 1 until it is
classified again. A plan whose recordings stay current never closes an account.
