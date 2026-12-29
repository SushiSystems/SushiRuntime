# Replay guide

**Describes:** `applications/examples/replay_demo.cpp`, `modules/foundation/report/include/SushiRuntime/report/replay_statistics.hpp`, `applications/benchmarks/graph_runtimes/sushiruntime/chain_recording.cpp`

How to launch a whole graph once per step, how to see that the runtime does it, and what to do when
it does not. A replay records the graph once as a SYCL command graph and submits that recording at
every step, or once for several steps of a small graph.
[The architecture](../architecture/ARCHITECTURE.md#run) describes the layers a plan runs on, and
[the benchmarks](../reference/BENCHMARKS.md) say what a replay gains and where it loses.

## Turn it on

```cpp
        // A plan the device cannot record runs as a chain and leaves the same bytes.
        graph.allow_replay(allow_replay);
```

Source: `applications/examples/replay_demo.cpp`

`allow_replay(true)` is the whole opt-in on a `Graph`. A `DynamicGraph` needs `allow_chain(true)`
beside it, since only a plan that runs as a chain replays. The call asks and never forces: a plan
that cannot be recorded runs as it did before.

A replay pays when a graph of short kernels runs many steps. A program that records other work before
every run pays for the recording each time and should leave the replay off.

## See what ran

`RunReport::layer` is `ExecutionLayer::Replay` for a replayed run, and `RunReport::replay` describes
the recording:

| Field | Says |
| --- | --- |
| `layout` | How the nodes were laid out: `EveryEdge` keeps each dependency as an edge, `CostedLanes` runs the lanes a cost model picked, `OneLane` runs one node after the other |
| `lanes`, `edges` | The size of that layout |
| `idle_kernels` | Kernels that do nothing, recorded at the ends of a graph whose many roots or sinks make it dear to launch |
| `steps_per_launch` | Steps one submission runs, more than one for a small graph |
| `predicted_step_us` | The step time the cost model priced, for one step a launch; zero when it priced none, as for a graph one node wide |
| `measured_step_us` | The step time a race of layouts measured on the plan's own steps; zero until the race ends, and when there was none |

`sr run sr_replay_demo` runs one graph as a chain and as a replay and prints both. By default the
runtime times up to three layouts on the first steps of the plan and keeps the fastest. In one long
run that takes at most 130 submissions. Shorter runs can need more between them, since what is left
of a run after its last whole burst of 8 is not timed. When you time a replay yourself, start after
the race, as the demo does.

## When a plan is not replayed

Run with `SR_LOG_LEVEL=execution=debug`. The runtime logs the reason once for each plan it builds:

| The log says | What you can do |
| --- | --- |
| "The plan runs on the scheduler, not as a chain", and why | Remove what the line names, such as native host work or a second device. [The architecture](../architecture/ARCHITECTURE.md#run) lists every case |
| "a node is a task body that does not promise to submit the same work at every run" | Set `submits_fixed_work` in the node's `NodeOptions` if it is true of the body |
| "a node is a task body that does not promise to order its work after the events it is handed" | Set `orders_after_dependencies` if it is true of the body |
| "a node reads host state at submit that may change between steps" | For a rule over a `State`, record two rules over two buffers, A to B and B to A, and run half the steps. For `Recorder::resolve()` with a count from `LateCount::from_host()`, let a kernel write the count and read it with `LateCount::from_device()` |
| "layer 2 was not verified on the device's backend, or its driver has no command graphs" | Replays run on CUDA, on OpenCL and on SushiSYCL's CPU device. `RuntimeConfig::replay_unverified_backends` admits any device whose driver records graphs, where the runtime's tests have not run |
| "its reuses made it record again before its replays paid for it" | Record the same captures at every reuse, or leave the replay off |
| A record at `WARN` that a recording or a replay failed | Read its message, which says what runs in its place: a recording on one lane, launches of one step, or the chain until the plan is compiled or composed again |

The log does not say so when you asked for another layer yourself. `force_scheduler` and `force_chain`
ask for one, and so does a run observer, a profiler session included: a timed run needs an event for
each node, and a replay has one for the launch.

## Promise fixed work for a task body

`add_task()` hands your function a queue, and the runtime cannot see what the function submits. Two
fields of `NodeOptions` tell it. With `submits_fixed_work` you promise that the body submits the same
kernels with the same captures and ranges at every run, waits for nothing and touches no operand on
the host. With `orders_after_dependencies` you promise that all of its work waits for the events it is
handed, and that the event it returns ends all of it.

A replay calls the body while it records and at no step after that, so a body that breaks the first
promise replays the work of its first run. Kernels launched with `add()` need no promise.

## What a replay changes for your code

- A kernel reads what its buffers hold when it runs. A value it captured stays as recorded until you
  record the graph again with another one.
- The host calls the providers of a `Dynamic` before it submits a step, while earlier steps may still
  run. A provider must not read what a kernel of the same run writes.
- With a `before_each_step()` hook the runtime waits after every step and launches one step at a time.
- `cancel()` stops the next launch from being submitted. A `run(steps)` does not wait between its
  launches, so the steps already submitted, which can be many, run to their end.
- A kernel must not wait for another kernel. In a recording of one lane the one it waits for would
  start only after it ends.

## Record a graph again

A graph that is cleared and recorded again with the same captures keeps its recording. The first time
a capture changes, the graph is recorded again; from then on the runtime updates the recording in
place where the device allows it. When a kernel or the shape changed, it records the graph again. A
graph that holds a launch over an `NdRange` or a raw command group is recorded again at every reuse,
since the runtime cannot compare what those captured.
[The rebuild workload](../reference/BENCHMARKS.md#w4-rebuild) times a reuse, an update and a rebuild
beside raw CUDA.

## Give a kernel a value that changes

A value a kernel captured is part of the recording, so a changed value costs an update of the graph.
Put it in a buffer. The host writes it to a `Residency::Host` buffer once the run before has ended,
the graph's first kernel copies it to a device buffer, and the kernels that need it read it from
there. No capture changes then, and the replay keeps its recording:

```cpp
        graph.add(nodes, SushiRuntime::Reads(given), SushiRuntime::Writes(handed),
                  [source, block](std::size_t k) { block[k] = source[k]; });
```

Source: `applications/benchmarks/graph_runtimes/sushiruntime/chain_recording.cpp`

A kernel can also read the host buffer itself, without the copy. Then each of its threads reads over
the bus, which a kernel of many short threads pays for. [The benchmarks
page](../reference/BENCHMARKS.md#values-handed-over-by-the-first-kernel) times a captured value
beside a handed one.

## Compare layouts

Four fields of `RuntimeConfig` each fix one choice, for a comparison or an ablation. The bytes a run
leaves stay the same under all of them.

| Field | Fixes |
| --- | --- |
| `replay_lanes` | `ReplayLanes::Single` for one lane, `ReplayLanes::EveryEdge` for each dependency as an edge |
| `replay_lane_count` | The number of lanes |
| `replay_race` | `false` keeps the layout the cost model prices lowest and times nothing |
| `replay_launch_nodes` | The steps in a launch: as many whole steps as fit in this many nodes, and at least one |

The comparison with raw CUDA, Taskflow and Kokkos takes the same choices as options:

```bash
sr bench graph_runtimes -- --path replay --workload fan_out --layout all
```
