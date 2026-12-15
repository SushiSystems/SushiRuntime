# chain_replay

**Describes:** `modules/engine/execution/include/SushiRuntime/execution/chain_replay.hpp`, `modules/engine/execution/source/chain_replay.cpp`, `modules/engine/execution/include/SushiRuntime/execution/launch_budget.hpp`, `modules/engine/execution/source/launch_budget.cpp`

Layer 2 of [the GRAPH_REPLAY topic](../../../../docs/design/GRAPH_REPLAY/README.md): a chained plan
recorded once into a command graph and replayed once per step, or several steps per launch. The
[module README](../README.md) links this page.

## ChainReplay

One ChainReplay lives for one run of a plan that `prepare_replay()` recorded. Each submit_step()
calls `RecordedSteps::submit()` once, on the same untimed in-order queue a ChainRun of the plan
uses, and finish() is the run's single wait. A run is never timed: the step loop sends a timed run
to ChainRun, because a replay yields one event and not one per node. Like
ChainRun it returns `Result<void>` through `Internal::SYCL::translate_exceptions()`, drains the queue
in its destructor when finish() was not reached, and marks itself on the engine with a
`ChainedRunMark`. The zones are `chain.replay_step`, `chain.replay_launch` and `chain.wait`.

submit_launch() replays the plan's launch, `ReplayRecordings::launch()`, which runs
`RecordedSteps::steps()` steps per submission. The step loop calls it only for a run of a fixed
step count after `prepare_launch_steps()` returned true, and asserts that the recording exists.

The recording, `RecordedChain`, decides how a step is submitted. One without a late-bound window
submits through `execute_graph()` of `sycl_ext_oneapi_enqueue_functions`, which asks the queue for
no event, so steps go back to back. One with such a window keeps the event of its last replay from
`queue::ext_oneapi_graph` and waits on it before it writes the words again, because the device
reads them while the replay executes.

## prepare_replay, prepare_launch_steps and replay_refusal

`prepare_replay()` settles once per classification whether a chained plan replays. A plan whose
`ReplayRecordings::step()` is set replays; one whose `ReplayRecordings::refusal()` is set does not; any
other is checked and recorded. `replay_refusal()` walks the chain's order and refuses a task body, a
node whose `SubmitForm` is `StepBound` or `DeviceSized`, and a `LateWindow` with a device count or
base slot. `replays_on()` admits a device of the CUDA or OpenCL backend whose driver reports
`aspect::ext_oneapi_limited_graph`, since an OpenCL driver without command buffers refuses every
recording, and none where the SYCL implementation has no `sycl/ext/oneapi/experimental/graph.hpp`,
as AdaptiveCpp has none. A refusal is kept through
`ReplayRecordings::refuse()` and logged at `DEBUG` under `sushiruntime.execution`, as classify_chain() logs its
own.

The recording runs on a private in-order queue of the plan's device, so it captures nothing another
thread submits to the shared queue, and submits each node with no event dependency through
`Internal::Graph::submit_task()`. A `LateWindow` node is submitted while its
`LateBindings::replay_words` points at its three words in one host-USM block, and the pointer is
cleared after it, so layer 1 never lowers the node to the recorded form. What recording or
finalizing throws is logged once at `WARN` and sets the refusal; the run continues on layer 1.

`prepare_launch_steps()` records once per plan `launch_steps()` copies of the chain's order, one
after another on the same kind of private queue, under the zone `chain.record_launch`.
`launch_steps()`, in `launch_budget.cpp`, divides the node budget `K_LAUNCH_NODE_BUDGET` by the
node count and gives 1 when that is under two or a node is a `LateWindow`, whose copies would share
one set of host words. A recording that throws is logged once at `WARN` and calls
`ReplayRecordings::refuse_launch()`, and the plan's runs replay one step per launch
(`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, phase 18).
The recording is held behind `Internal::Graph::RecordedSteps`, so the graph module owns it without
naming the graph extension (`docs/design/GRAPH_REPLAY/README.md`, "Layer 2: record and replay").
