# step layers

**Describes:** `modules/surface/api/source/layer_choice.hpp`, `modules/surface/api/source/layer_choice.cpp`, `modules/surface/api/source/layer_steps.hpp`, `modules/surface/api/source/layer_steps.cpp`, `modules/surface/api/source/batch_steps.hpp`, `modules/surface/api/source/batch_steps.cpp`

Three private units of `source/` that drive the steps `run_steps()`, `submit_batch()` and
`finish_batch()` keep the books of ([detail/README.md](../include/SushiRuntime/api/detail/README.md),
"run_steps"). The [module README](../README.md) links this page.

## layer_choice.hpp

### choose_run_layer

A graph's run placement policy is asked first, when the graph has one, and a `Host` answer for a
plan the host can run takes the host. Otherwise a chain is taken when the graph allows it, the plan
classified as one, and the runtime was not told to force the scheduler; a replay when the graph
allows that too, the run is not timed and `prepare_replay()` recorded the plan. The choice is its
own unit so a new layer or rule changes it alone, not the loops or the books.

## layer_steps.hpp

### run_layer_steps

One loop per way of driving steps: the scheduler's, which waits on each step; the in-order one,
which `ChainRun`, `ChainReplay` and `HostStepRun` share; and the replay's launches of several steps.
A replay is told how many submissions the run still makes before it waits, since a lane race times
bursts of them, and the `SteppedRun` a loop returns carries the statistics of what was replayed.
Each loop takes the engine's `CancelSignal` once and reads it before every step or launch, one
atomic load, where asking the engine cost a virtual call and three pointers.

## batch_steps.hpp

### prepare_batch_step

The engine runs a batch as one sequence and calls this prelude before each step of each entry, as
the in-order loops call `ready_step()`: it rearms the plan first, so a step whose hook threw still
ends, then advances the States, writes the entry's counts and runs the hooks. A throw is kept on the
entry and cancels the run. `step_run.cpp` hands the function to the engine and keeps the books.
