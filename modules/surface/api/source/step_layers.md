# step layers

**Describes:** `modules/surface/api/source/layer_choice.hpp`, `modules/surface/api/source/layer_choice.cpp`, `modules/surface/api/source/layer_steps.hpp`, `modules/surface/api/source/layer_steps.cpp`, `modules/surface/api/source/step_submitter.hpp`, `modules/surface/api/source/single_step_submitter.hpp`, `modules/surface/api/source/replay_submitter.hpp`, `modules/surface/api/source/replay_submitter.cpp`, `modules/surface/api/source/layer_submitters.hpp`, `modules/surface/api/source/batch_steps.hpp`, `modules/surface/api/source/batch_steps.cpp`, `modules/surface/api/source/batch_run.hpp`, `modules/surface/api/source/scheduled_batch_run.hpp`, `modules/surface/api/source/scheduled_batch_run.cpp`, `modules/surface/api/source/in_order_batch_run.hpp`, `modules/surface/api/source/in_order_batch_run.cpp`

The private units of `source/` that drive the steps `run_steps()`, `submit_batch()` and
`finish_batch()` keep the books of ([detail/README.md](../include/SushiRuntime/api/detail/README.md),
"run_steps"). The [module README](../README.md) links this page.

## layer_choice.hpp

### choose_run_layer

A graph's run placement policy is asked first, when the graph has one, and a `Host` answer for a
plan the host can run takes the host. Otherwise a chain is taken when the graph allows it, the plan
classified as one, and the runtime was not told to force the scheduler; a replay when the graph
allows that too, the run is not timed and `prepare_replay()` recorded the plan. The choice is its
own unit so a new layer or rule changes it alone, not the loops or the books.

### choose_batch_layers

A batch runs on one in-order queue when every entry can: its plan runs as a chain on the same device
as the others, no partition times its steps, and nothing of the caller's is called between two steps.
One entry that cannot sends the whole batch to the scheduler, and the reason is logged at `DEBUG`.

Two things are called between steps: a `before_each_step()` hook, which may write what the next step's
kernels read, and a provider of a `Dynamic` or of a `from_host()` count, which may read what the step
before wrote. The host would have to wait before each such call. The scheduler does that on its own
threads, and the caller keeps its thread. `StepMachinery::asks_provider()` says whether a graph has a
provider; a value the entry gives a count stands in for the count's. The first step of the batch has no
step before it, so a batch whose only provider is asked there stays in order.

Each entry then takes its own layer, by the rules a run follows. An entry with counts of its own is
chained even when its graph allows a replay, since a recording keeps the counts it was made with. On
AdaptiveCpp every batch goes to the scheduler: work there may advance only while a thread waits
(`K_ADVANCES_UNWAITED`), so a caller that polls `ready()` would never see the end.

## step_submitter.hpp

### StepSubmitter

Submits the steps of one plan from the calling thread. `SingleStepSubmitter<ChainRun>`,
`SingleStepSubmitter<HostStepRun>` and `ReplaySubmitter` are its kinds, so one loop drives them all.
`next_launch()` says what to submit next: a whole launch while the run still holds one, then single
steps, and how many submissions are left before the host waits, which the lane race needs to time its
bursts. `with_submitter_kind()` of `layer_submitters.hpp` names the kind of a layer: a blocking run
builds it on its stack, so a repeated run allocates nothing, and a batch on the heap.

`ReplaySubmitter` records the launch of several steps in its constructor, and only for a run that
fills one. A batch makes the submitters of all its entries before it submits the first step, because
a plan must not be recorded while a step of it is in flight.

## layer_steps.hpp

### run_layer_steps

Two loops. The scheduler's waits on each step. The in-order one takes a `StepSubmitter`, readies each
step of a launch, submits it, and waits after every step or once at the end. The `SteppedRun` it
returns carries the statistics of what was replayed and whether a cancel cut the run short: on the
scheduler any cancel does, since the pool skips the rest of the step it meets, and in order only one
that leaves a step out. Each loop takes the engine's `CancelSignal` once and reads it before every
step or launch, one atomic load, where asking the engine cost a virtual call and three pointers.

## batch_steps.hpp

### prepare_batch_step

Both kinds of batch call this before each step of each entry, as the in-order loop calls
`ready_step()`: it rearms the plan first, so a step whose hook threw still ends, then advances the
States, writes the entry's counts and runs the hooks. A throw is kept on the entry and cancels the
run. The first step of an entry returns the counts of the entry before to their own source, so an
entry with no counts resolves what its graph's provider returns.

## batch_run.hpp

### BatchRun

`submit_batch()` holds the started batch as a `BatchRun` and asks it for its end, so the handle, the
report and the check of host accesses know no layer. A public header names the type only behind a
pointer: `batch_finished()` and `BatchRunDeleter` of `step_run.hpp` reach it. `ScheduledBatchRun` hands
the entries to the engine as one sequence; the pool's threads submit each step once the one before has
ended, and an error in a step starts no later one.

`InOrderBatchRun` submits every step from the thread that called `run_async()`, and then a queue marker
whose event answers `ready()`; a queue that refuses the marker is waited for there. The call returns
once every step is submitted. A chain submits each node and a replay one launch, so a long batch of
chains holds the caller longest. The host waits inside the call for the bursts a lane race times: those
of an undecided race, and later one now and then of its winner. An asynchronous device error is found
by `wait()`, so later steps have run by then. A `cancel()` after `run_async()` returned finds nothing
left to stop, and the report does not say `cancelled`.
