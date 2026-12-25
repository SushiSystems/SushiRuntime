# chain_replay

**Describes:** `modules/engine/execution/include/SushiRuntime/execution/chain_replay.hpp`, `modules/engine/execution/source/chain_replay.cpp`, `modules/engine/execution/include/SushiRuntime/execution/launch_budget.hpp`, `modules/engine/execution/source/launch_budget.cpp`, `modules/engine/execution/source/explicit_recorded_graph.cpp`, `modules/engine/execution/source/queue_recorded_chain.cpp`, `modules/engine/execution/source/replay_executable.cpp`, `modules/engine/execution/source/recorded_captures.cpp`

Layer 2 of [the GRAPH_REPLAY topic](../../../../docs/design/GRAPH_REPLAY/README.md): a chained plan
recorded once into a command graph and replayed once per step, or several steps per launch. The
[module README](../README.md) links this page.

## ChainReplay

One ChainReplay lives for one run of a plan that `prepare_replay()` recorded. `submit(steps)`
calls `RecordedSteps::submit()` once, on the same untimed in-order queue a ChainRun of the plan
uses, and finish() is the run's single wait. A `steps` of 1 replays the step,
`ReplayRecordings::step()`; any other count replays the launch, `ReplayRecordings::launch()`, and
asserts that it exists and runs that many steps a submission. The step loop asks for a launch only in
a run of a fixed step count, after `prepare_launch_steps()` returned true, and only while at least a
launch's steps are left, so the run never asks the end predicate about a step ahead of it. A run is
never timed: the step loop sends a timed run to ChainRun, because a replay yields one event and not
one per node. Like ChainRun it returns `Result<void>` through
`Internal::SYCL::translate_exceptions()`, drains the queue in its destructor when finish() was not
reached, and marks itself on the engine with a `ChainedRunMark`. The zones are `chain.replay` and
`chain.wait`.

`ReplayExecutable` decides how a recording is submitted. One without a late-bound window submits
through `execute_graph()` of `sycl_ext_oneapi_enqueue_functions`, which asks the queue for no event,
so steps go back to back. One with such a window keeps the event of its last replay from
`queue::ext_oneapi_graph` and waits on it before it writes the words again, because the device reads
them while the replay executes.

## prepare_replay, prepare_launch_steps and replay_refusal

`prepare_replay()` settles once per classification whether a chained plan replays. A plan whose
`ReplayRecordings::step()` is set replays; one whose `ReplayRecordings::refusal()` is set does not; any
other is checked and recorded. `replay_refusal()` walks the chain's order and refuses a task body, a
node whose `SubmitForm` is `StepBound`, and a `LateWindow` with a device count or base slot. `replays_on()` admits a device of the
CUDA or OpenCL backend, or of the CPU backend SushiSYCL runs itself, that reports
`aspect::ext_oneapi_limited_graph`, since an OpenCL driver without command buffers refuses every
recording, and none where the SYCL implementation has no `sycl/ext/oneapi/experimental/graph.hpp`,
as AdaptiveCpp has none. A refusal is kept through
`ReplayRecordings::refuse()` and logged at `DEBUG` under `sushiruntime.execution`, as classify_chain() logs its
own.

`ExplicitRecordedGraph` records the plan node by node into a modifiable graph of the plan's device,
so it captures nothing another thread submits. Each node is added with
`property::node::depends_on` naming the nodes the lane plan keeps as its sources
([the lane planning page](lane_planning.md)); `make_edge` is not called, since it checks for a cycle
at every edge. Under `ReplayLanes::Costed` a plan wider than one node is recorded once for each
lane candidate and raced as `RacedSteps` ([the lane planning page](lane_planning.md)); the first
candidate is recorded here, the others at their first turn. The `chain.lanes` zone covers the
planning, `chain.record` the adding and `chain.finalize` the finalize. A `LateWindow` node is added while its `LateBindings::replay_words`
points at its three words in one host-USM block, and the pointer is cleared after it, so layer 1
never lowers the node to the recorded form.

When the device refuses the explicit recording with a `sycl::exception`, the refusal is logged at
`WARN` and `QueueRecordedChain` records the plan as before: a private in-order queue in recording
mode, every node submitted with no event dependency through `Internal::Graph::submit_task()`. What a
node's own command group throws is not a refusal and reaches the caller. What either recording or
the finalize throws there is logged once at `WARN` and sets the refusal; the run continues on
layer 1.

`prepare_launch_steps()` records once per plan `launch_steps()` copies of the chain's order, under
the zone `chain.prepare_launch`, as `prepare_replay()` records one under `chain.prepare`. In the
explicit recording a copy starts after the copy before it ends: a copy's start nodes depend on the
previous copy's end nodes directly when either side has one node, and otherwise through one empty
node, so the edges between copies grow with their sum and not their product.
`launch_steps()`, in `launch_budget.cpp`, divides the node budget `K_LAUNCH_NODE_BUDGET` by the
node count and gives 1 when that is under two or a node is a `LateWindow`, whose copies would share
one set of host words. A recording that throws is logged once at `WARN` and calls
`ReplayRecordings::refuse_launch()`, and the plan's runs replay one step per launch
(`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, phase 18).
The recording is held behind `Internal::Graph::RecordedSteps`, so the graph module owns it without
naming the graph extension (`docs/design/GRAPH_REPLAY/README.md`, "Layer 2: record and replay").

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
