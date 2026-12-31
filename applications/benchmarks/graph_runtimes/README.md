# graph_runtimes

**Describes:** `applications/benchmarks/graph_runtimes/`

Runs five GPU task-graph workloads on SushiRuntime and on three contenders, raw CUDA, Taskflow
and Kokkos, with the same kernel bodies, the same timing and the same output check, and appends
one CSV row per measured case. [`docs/reference/BENCHMARKS.md`](../../../docs/reference/BENCHMARKS.md)
holds the recorded results; [GRAPH_REPLAY](../../../docs/design/GRAPH_REPLAY/README.md) phase 15
and [`REPLAY_COST_MODEL.md`](../../../docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md) say what the
rows are for.

## Running it

```bash
sr build --type release                                # builds sr_graph_runtimes
sr bench graph_runtimes                                # every SushiRuntime row
sr bench graph_runtimes -- --workload chain --size 16  # options go after --
sr bench graph_runtimes -- --path replay --layout all  # one replay row per layout, an ablation
sr bench graph_runtimes --contenders                   # also raw CUDA, Taskflow and Kokkos
```

`sr bench` asks each program for its rows with `--list-rows` and the options given, then runs
every row in a process of its own, with the options that row's line names; Timing says why.
`--contenders` configures and builds `contenders/` in `build/<compiler>-release-contenders` with nvcc
and, on Windows, `cl`, then runs each contender program it built the same way. It finds
the CUDA toolkit through `cuda_root` in `cli/config.local.toml` or `CUDA_PATH`, a Kokkos
install through `kokkos_root` or `third_party/kokkos-install` below the SushiSystems home, and a
Taskflow checkout through `taskflow_root` or `third_party/taskflow`. A missing Kokkos or Taskflow
is reported and skipped; raw CUDA always builds.

| Option | Default | Effect |
| --- | --- | --- |
| `--workload chain\|fan_out\|wavefront\|rebuild\|pipeline\|all` | `all` | The workloads to run |
| `--size N` | the table's sizes | One size in place of the defaults below |
| `--steps S` | the table's steps | Steps, or rebuild iterations, per sample |
| `--path NAME\|all` | `all` | One path: `scheduler`, `chain`, `replay`, `stream`, `graph` or `graph_idle_ends` |
| `--shape steps\|each\|all` | `all` | One call shape |
| `--variant none\|reuse\|update\|rebuild\|record\|handed\|all` | `all` | One W4 variant; every other row's is `none` |
| `--memory device\|shared` | `device` | Device memory, or migrating memory |
| `--layout raced\|predicted\|every_edge\|one_lane\|lanes_K\|all` | `raced` | How a replay row lays its recording out |
| `--launch-nodes N` | 16 | A launch of a replay runs as many whole steps as fit in N nodes, and at least one |
| `--samples N` | 15 | Timed samples per row |
| `--warmup N` | 30 | Untimed samples before them; a race of three layouts needs 25 of one step |
| `--csv FILE` | `graph_runtimes.csv` in the Release tree | The result file rows are appended to |
| `--list-rows`, first | | Measures nothing; prints one line per row, the options that run that row alone |

## The workloads

Every kernel body is the same on every runtime. `sushiruntime/` writes each as a lambda passed
to `Graph::add`; `contenders/common/workload_functors.cuh` writes it once as a functor that raw
CUDA and Taskflow launch through one `__global__` template and Kokkos runs as a `parallel_for`.
Each step produces the same output, so the check after timing holds for any step count.

| Workload | Name | One step | Sizes (steps per sample) | Unit |
| --- | --- | --- | --- | --- |
| W1 | `chain` | N single-item kernels; kernel k sets `v[k+1] = v[k] + 1` | N = 1 (100), 16 (50), 256 (10), 1024 (5) | µs per node |
| W2 | `fan_out` | W single-item branches `b[i] = in[i] + 1`, then one single-item join summing `b` | W = 16, 64, 256 (10) | µs per step |
| W3 | `wavefront` | A G×G grid; cell (r, c) sets its 4096 floats to the larger of its top and left neighbours plus one | G = 8, 16 (10) | µs per step |
| W4 | `rebuild` | W1's chain recorded, built and run once, from nothing, every iteration | N = 16, 256 (10) | µs per node |
| W5 | `pipeline` | Sixteen AXPY stages `out = 2 x + in` over 1,048,576 floats, ping-ponged over two arrays | 2^20 (5) | µs per step |

The oracles are in `harness/workload_oracles.cpp`: W1 and W4 end at `v[N] = N`, W2 at
W(W + 1)/2, W3 at r + c + 1 in every float of cell (r, c), W5 at 32 in every element.

## The rows

A row is one runtime, one path, one call shape and one workload size.

| Runtime | Path | What runs |
| --- | --- | --- |
| `sushiruntime` | `scheduler` | `RuntimeConfig::force_scheduler`: layer 0, the work-stealing scheduler |
| `sushiruntime` | `chain` | The default graph: layer 1, one in-order queue, when the plan chains |
| `sushiruntime` | `replay` | `Graph::allow_replay(true)`: layer 2, the plan recorded as a command graph and launched whole, several steps at once when it is small |
| `raw_cuda` | `stream` | Every node launched in build order on one non-blocking stream |
| `raw_cuda` | `graph` | Nodes and edges added with `cudaGraphAddKernelNode`, instantiated once |
| `raw_cuda` | `graph_idle_ends` | The same graph between two kernels of one thread that do nothing: one before every root and one after every sink |
| `taskflow` | `graph` | `tf::cudaGraph::kernel` and `cudaTask::precede`, run as a `tf::cudaGraphExec` on a `tf::cudaStream` |
| `kokkos` | `stream` | Every node a `parallel_for` on one `Kokkos::Cuda` instance |
| `kokkos` | `graph` | `Kokkos::Experimental::Graph` built with `then_parallel_for` and `when_all`, instantiated once |

The `ran_path` column holds what ran: for SushiRuntime the layer `RunReport::layer` named, so a
replay row that fell back to the chain says `chain`.

A replay row also has a layout, which says what of the replay it measures:

| Layout | What is recorded |
| --- | --- |
| `raced` | The runtime's default: the candidates of its cost model, raced on the row's own steps |
| `predicted` | The candidate the cost model prices lowest, with no race |
| `every_edge` | Every dependency of the plan as an edge, and nothing else |
| `one_lane` | Every node after the one before it |
| `lanes_K` | K lanes, for any K from 1 to 4096 |

`--layout all` gives W2 and W3 a row for each of the first four and for 2, 4, 8 and 16 lanes. W1,
W4 and W5 run one node at a time, so every layout records the same graph and `all` gives them the
`raced` row alone. `raced` less `predicted` is what the race adds to the cost model; `predicted`
less the best row is what the model misses. A race of three candidates ends within 25 runs, so the
default `--warmup` of 30 leaves it out of the samples; `measured_step_us` is zero until it ends.

A sample runs the shape's steps in one of two call shapes. `steps` submits every step and waits
once: `Graph::run(steps)`, or S launches and one synchronize. `each` waits after every step:
S calls of `Graph::run(1)`, or a launch and a synchronize S times.

W4 waits after every iteration and has five variants. `rebuild` builds from nothing each time:
SushiRuntime renames the last rule so its plan cache misses, raw CUDA, Taskflow and Kokkos
create, instantiate and destroy a graph. The next two may keep what was built. `reuse` records the
same graph every time, and `update` the same graph whose kernels add another value than the time
before. SushiRuntime's plan cache reuses the plan in both; its replay compares what the kernels
captured, so it keeps the command graph under `reuse` and has to update it under `update`. Raw CUDA
does the same in both: it builds a new graph and updates the kept executable with
`cudaGraphExecUpdate`, instantiating anew only when the update is refused. So `update` compares two
updates, and `reuse` a comparison of captures with an update. Taskflow and Kokkos offer no
whole-graph update, so they have neither row. `graph_idle_ends` has no W4 row: a chain has one root
and one sink already.

`handed` does the work of `update` without a changed capture. The host writes the N values to pinned
host memory, the graph's first kernel copies them to device memory, and each kernel of the chain
reads its own from there. Every kernel captures the same addresses in every iteration, so nobody
records or updates again: each runtime makes its graph once, untimed, and an iteration writes the
values, launches and waits. The row divides by N like the others, although its graph has N + 1
kernels. The replay and every contender's `graph` path have it; the scheduler and the chain submit
each kernel with its captures anyway.

`record` is the replay's alone. Each iteration renames the last rule and compiles the plan, untimed,
then runs one step twice. The first run records and finalizes the command graph and replays it; the
second only replays. The row reports the first less the second, per node: what a recording of N nodes
costs.

## Timing

Each row makes its runner, places and fills its arrays and, on a graph path, builds and
instantiates its graph, all untimed. It then runs `--warmup` samples untimed and `--samples`
samples timed by `std::chrono::steady_clock` around the sample. A runner that times part of its
sample itself, as W4's `record` variant does, gives that time through
`WorkloadRunner::timed_micros()`, and the row reads it in place of the clock around the sample.
Each sample ends with the device finished. After the last sample the output is read back and compared with the oracle;
a row that differs says `verified=no`, and the program exits 1.

A row reports the median, the quartiles, the 95th percentile, the minimum and the maximum of its
samples, with linear interpolation between ranks.

A row measured after another in the same process starts on the device state the row before left.
On the RTX 3080 Ti under Windows, a CUDA context runs in P2: 1665 MHz on the cores and 9251 MHz on
the memory. About 1.5 s at 13 to 15% load, as on the scheduler's wavefront and fan-out rows, drops
it to P3, 780 MHz and 5001 MHz, or to P5. The driver keeps P3 through the next rows at 60 to 83%
load, which then run 1.82 times slower: 529 us in place of 291 for a replayed W3 step at 16 x 16,
437 in place of 240 for W5. A new context starts in P2 again. One process per row puts every
row, of every runtime, on that state. The scheduler's own rows keep the GPU at low load, so they
still run partly below P2; a context can do no other.

The scheduler's workers pause for 100 us when they find no work, and on Windows a pause or a sleep
of that length lasts until the next tick of the system timer. The tick is 15.6 ms unless a running
program asks for a finer one, so the scheduler's rows move with what else runs.
`sleep_100us_median_us` records the sleep the row met. Locking the GPU's clocks (`nvidia-smi -lgc` and `-lmc`, as an administrator) and
closing other programs make rows comparable across sessions.

## What differs between runtimes

- Launch geometry: raw CUDA and Taskflow launch 256 threads a block, and one thread for a
  single-item kernel. SushiRuntime and Kokkos choose their own work-group sizes.
- Memory: the contenders' arrays are `cudaMalloc` or `cudaMallocManaged` allocations their
  kernels reach by raw pointer; Kokkos runs on them without Views. SushiRuntime's are buffers of
  `Residency::Device` or `Residency::Shared`.
- Joins in Kokkos: `when_all` takes a fixed count of nodes, so a join of more than 16 nodes is a
  tree of `when_all` nodes over at most 16 each. W2 at W = 256 has 17 of them; raw CUDA and
  Taskflow give the join its 256 edges directly.
- Streams: Taskflow's `tf::cudaStream` comes from `cudaStreamCreate`; raw CUDA's streams are
  non-blocking.
- Language: SushiRuntime's side is C++17 built with the project's SYCL toolchain. The contenders
  are C++20, which Taskflow 4 and Kokkos 5 need, built with nvcc and the host compiler their
  installs were built with.
- Errors: Taskflow reports a CUDA failure by throwing, which the driver turns into the row's
  note; Kokkos aborts the process.

## The result file

The file is CSV, appended to across runs and programs. A new file starts with comment lines,
each `# <key>: <value>`: `format_version`; the machine's `operating_system`, `processor`,
`logical_processors`, `gpu_scheduling` (Windows hardware-accelerated GPU scheduling),
`driver_model` (each NVIDIA GPU's, as `nvidia-smi` names it: `WDDM` or `TCC`) and `power_scheme`
(the active Windows power plan's GUID). The column line follows. SushiRuntime's program and each
contender's append to the same file, so what differs between programs is a column of each row.

| Column | Holds |
| --- | --- |
| `runtime`, `runtime_version` | Who ran the row, and its version |
| `build_type`, `sycl_runtime` | The CMake configuration the row's program was built in, and the SYCL implementation it runs on as `SushiRuntime::sycl_toolchain()` names it, or `none` for a contender |
| `device` | The GPU and its driver, as the runtime names them |
| `path`, `ran_path` | The path asked for, and the path that ran |
| `variant` | `reuse`, `update`, `rebuild`, `record` or `handed` for W4, `none` otherwise |
| `shape`, `memory` | The call shape and the memory kind |
| `workload`, `size`, `steps` | The workload, its N, W, G or element count, and its steps per sample |
| `layout`, `launch_nodes` | What a replay row asked of its recording; `none` and 0 on every other path |
| `recorded_layout` | The layout of the recording the last sample replayed, as `SushiRuntime::name_of(RecordedLayout)` names it, or `none` |
| `lanes`, `edges`, `idle_kernels` | That recording's lanes, its edges between the plan's nodes in one step, and the idle kernels at its ends |
| `launch_steps` | The steps one launch of it runs |
| `predicted_step_us`, `measured_step_us` | A step's time as the cost model prices it for one step a launch, and as the race measured it, or 0 |
| `unit` | `us_per_node` or `us_per_step` |
| `median`, `lower_quartile`, `upper_quartile`, `p95`, `minimum`, `maximum` | The samples, in the unit |
| `samples` | The count of timed samples |
| `sleep_100us_median_us` | How long `std::this_thread::sleep_for(100 us)` lasted just before the row, median of 11, in us |
| `verified` | `yes` when the output equalled the oracle |
| `note` | What failed, or empty |

A comma, a quote or a line break inside a text field is written as a space, so no field is quoted.
`harness/csv_report.hpp` owns the format. Every version the code meets:

| `format_version` | Read as |
| --- | --- |
| 1 | As 2, without `driver_model`, `build_type` and `sycl_runtime` in the header |
| 2 | As 3, with `build_type` and `sycl_runtime` in the header, naming the program that started the file, and not in each row |
| 3 | As 4, without the nine columns from `layout` to `measured_step_us` |
| 4 | Current; written by every program |

## Layout

| Folder | Holds |
| --- | --- |
| `harness/` | Plain C++17 shared by every program: options, the workloads and their oracles, the rows each path runs, the timing driver, statistics, the CSV report and the machine facts, with one adapter file per platform; `harness_sources.cmake` lists its sources for both CMake projects and the tests |
| `sushiruntime/` | `sr_graph_runtimes`: one runner per workload over `GraphSession`, which owns a runtime set up for one path on one kind of device, the GPU here and the CPU in the tests; built by the project's CMake when `SR_BUILD_BENCHMARKS` is on |
| `contenders/` | A CMake project of its own: the workload programs written once over a builder, one backend per contender path, and one program per contender; `ContenderCatalog` reads its device through the function each program passes, so the tests build it without CUDA |
| `results/` | The CSV files of the recorded comparison, as the programs wrote them; [`BENCHMARKS.md`](../../../docs/reference/BENCHMARKS.md) says what each one holds. `rtx_3080_ti_windows_second_run.csv` belongs to the comparison of 0.12.0, and no table shows it |
