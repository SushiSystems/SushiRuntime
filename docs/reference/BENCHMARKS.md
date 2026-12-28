# Benchmarks

**Describes:** `applications/benchmarks/graph_runtimes/`

SushiRuntime against raw CUDA, Taskflow and Kokkos on five GPU workloads, on Windows. Every number
below is one row of one CSV, written on 2026-12-28 by the comparison that lives in the repository:

```bash
export SR_SYCL_TOOLCHAIN=sushisycl SR_SUSHISYCL_ROOT=<SushiSYCL package>
sr build --type release
sr bench graph_runtimes --contenders -- --csv graph_runtimes.csv
```

The CSV is kept as
[`results/rtx_3080_ti_windows.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows.csv),
with each row's 95th percentile, minimum, maximum and the sleep it met. The comparison's
[README](../../applications/benchmarks/graph_runtimes/README.md) holds the harness, the code each
contender runs, the CSV's columns and the options that run one workload or one size.
[Steps per launch and recording cost](#steps-per-launch-and-recording-cost) adds sizes the default
table does not run, from a CSV of their own.

## Test bed

| Component | Configuration |
| --- | --- |
| GPU | NVIDIA GeForce RTX 3080 Ti (SM 8.6, 80 SMs), driver CUDA 13.5 under WDDM, hardware-accelerated GPU scheduling on |
| CPU | AMD Ryzen 5 7600X, 12 logical processors |
| Host OS | Windows 10 IoT Enterprise LTSC 2021, build 19044, power scheme High performance |
| SushiRuntime | 0.12.0, Release (`-O3 -DNDEBUG`), SushiSYCL at `1895c2f` with clang++ 23.1.1, CUDA backend for SM 8.6 |
| Raw CUDA | CUDA 12.6 runtime; nvcc 12.6.20 with MSVC 19.44 as host compiler, Release, C++20, `native` architecture |
| Taskflow | 4.1.0 (`4d760c4`), its CUDA graph interface, compiled as raw CUDA is |
| Kokkos | 5.3.99 (`b037a50`), static Release build with the CUDA backend for SM 8.6, compiled as raw CUDA is |

## Method

Each row runs in a process of its own. The program lists the rows its options select and the CLI
starts it once per row, so every row begins on a new CUDA context in the GPU's P2 state; the
comparison's README gives the clock trace that made this the rule. A row builds its arrays, and its
graph on a graph path, untimed. It then runs three warm-up samples and times 15 with
`std::chrono::steady_clock`, each sample ending with the device idle. Last, it reads the output back
and checks it against an oracle computed on the host. All 182 rows passed.

A cell gives the median and, in parentheses, the lower and upper quartile. Lower is better in every
table.

The same build ran the whole comparison again right after, kept as
[`results/rtx_3080_ti_windows_second_run.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_second_run.csv).
Between the two runs the median row moved by 0.2% on a graph path, 1.3% on a CUDA stream or the
chain layer and 3.1% on the scheduler; one row in ten moved by more than 2.4%, 6.3% and 47.1%. A gap
between two rows narrower than that is not a ranking. An editor ran on the machine during both runs.

Some short rows of the contenders came out up to twice as slow in one of the runs. The tables hold
the first run, where that hit raw CUDA Graph and Kokkos Graph on W1 at N = 1 in `run(steps)` (9.32 and
10.18 us, 4.48 and 4.81 in the second run) and Kokkos on W2 at W = 16 (192.9 us on a stream and
123.9 on a graph, 94.5 and 75.0 in the second). No ratio below is taken from those four rows.

A sample runs its steps in one of two call shapes. In `run(steps)`, SushiRuntime calls
`Graph::run(steps)` once, and a contender launches every step and synchronizes once. In `run(1)`,
SushiRuntime calls `Graph::run(1)` per step, and a contender launches and synchronizes per step.
The second shape adds a host round trip per step that every runtime pays: at N = 1 it costs Taskflow
and the two CUDA streams between 4.5 and 5.5 us.

The SushiRuntime rows name their layer: replay is layer 2 (`Graph::allow_replay(true)`), chain is
layer 1, the default, and scheduler is layer 0 (`RuntimeConfig::force_scheduler`). Each row ran on
the layer it asked for. The scheduler's workers sleep when idle, and on Windows a sleep lasts until
the system tick; the rows met a 100 us sleep that lasted 15.6 to 24.3 ms, which is why the
scheduler's quartiles are the widest.

The page held the numbers of SushiRuntime 0.8.1 built with Intel LLVM until this run. Release and
toolchain changed together, so a difference from those numbers belongs to neither alone.

## W1: dependent chain

N single-item kernels, kernel k setting `v[k+1] = v[k] + 1`, with 100, 50, 10 and 5 steps per
sample at N = 1, 16, 256 and 1024. Microseconds per node.

One `run(steps)` per sample:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 1.23 (1.22–1.23) | 1.14 (1.14–1.14) | 1.03 (1.02–1.03) | 1.03 (1.03–1.03) |
| Raw CUDA Graph | 9.32 (9.04–9.74) | 1.14 (1.13–1.15) | 1.02 (1.02–1.02) | 1.03 (1.03–1.03) |
| Taskflow CUDA Graph | 4.41 (4.15–4.80) | 1.14 (1.13–1.15) | 1.03 (1.02–1.03) | 1.03 (1.03–1.03) |
| Kokkos Graph | 10.18 (6.53–11.75) | 1.25 (1.24–1.25) | 1.11 (1.11–1.11) | 1.13 (1.13–1.13) |
| SushiRuntime chain (layer 1) | 5.22 (4.97–5.31) | 4.60 (4.47–4.82) | 4.91 (4.82–4.95) | 4.88 (4.80–5.00) |
| Raw CUDA Stream | 5.07 (5.00–5.27) | 4.95 (4.88–5.05) | 4.84 (4.68–5.02) | 4.68 (4.65–4.73) |
| Kokkos CUDA Stream | 5.26 (5.20–5.61) | 5.34 (5.28–5.43) | 5.36 (5.33–5.43) | 5.45 (5.42–5.46) |
| SushiRuntime scheduler (layer 0) | 17.92 (17.70–18.07) | 6.66 (6.63–18.64) | 5.84 (5.75–5.92) | 5.84 (5.76–5.96) |

`run(1)` per step:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 9.13 (8.85–9.24) | 1.50 (1.50–1.50) | 1.05 (1.05–1.05) | 1.03 (1.03–1.03) |
| Raw CUDA Graph | 9.85 (9.81–9.96) | 1.47 (1.46–1.48) | 1.04 (1.04–1.04) | 1.03 (1.03–1.03) |
| Taskflow CUDA Graph | 9.95 (9.75–10.05) | 1.47 (1.46–1.47) | 1.05 (1.05–1.05) | 1.03 (1.03–1.03) |
| Kokkos Graph | 9.79 (9.66–9.84) | 1.61 (1.57–1.80) | 1.13 (1.13–1.13) | 1.13 (1.13–1.13) |
| SushiRuntime chain (layer 1) | 9.88 (9.63–10.09) | 5.40 (5.37–5.48) | 4.91 (4.90–4.98) | 4.96 (4.90–4.99) |
| Raw CUDA Stream | 10.12 (9.82–10.36) | 5.32 (5.20–5.61) | 5.01 (4.97–5.03) | 4.97 (4.90–5.06) |
| Kokkos CUDA Stream | 9.78 (9.32–9.93) | 5.79 (5.77–5.83) | 5.37 (5.29–5.45) | 5.06 (4.94–5.12) |
| SushiRuntime scheduler (layer 0) | 35.76 (35.38–36.81) | 8.00 (7.90–8.40) | 5.93 (5.84–6.15) | 5.89 (5.81–6.47) |

In `run(steps)` a one-node step costs 1.23 us on SushiRuntime's replay, against 4.41 us on Taskflow
and, in the second run, 4.48 on raw CUDA Graph and 4.81 on Kokkos Graph.
[Phase 18](#steps-per-launch-and-recording-cost) records 16 steps into one launch, while a contender
launches one graph per step, as the workload defines it. In `run(1)` every runtime launches per step,
and the four sit between 9.13 us (SushiRuntime's replay) and 9.95 us (Taskflow). From N = 16 the
replay ties raw CUDA Graph and Taskflow, 2% above them at most, and is 7 to 9% below Kokkos Graph: at
N = 256 in `run(steps)` a node costs 1.03 us against 1.02, 1.03 and 1.11.

Without a graph, SushiRuntime's chain layer runs a node at N = 256 and 1024 within 5% of raw CUDA
Stream, above it in `run(steps)` and below it in `run(1)`, and 2 to 14% below Kokkos CUDA Stream from
N = 16.

## W2: fork-join fan-out

W single-item branches `b[i] = in[i] + 1`, then one single-item join summing `b`, ten steps per
sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 20.1 (20.0–20.1) | 70.0 (70.0–70.0) | 269.9 (269.9–270.0) |
| Raw CUDA Graph | 70.0 (68.2–70.5) | 260.0 (256.5–270.5) | 999.2 (993.0–1007.0) |
| Taskflow CUDA Graph | 70.7 (70.1–72.3) | 261.0 (257.9–264.9) | 1005.8 (994.8–1014.1) |
| Kokkos Graph | 69.8 (68.0–70.4) | 254.8 (251.3–262.9) | 1001.9 (994.5–1019.7) |
| SushiRuntime chain (layer 1) | 85.9 (82.5–99.5) | 324.5 (321.4–325.6) | 1285.8 (1272.8–1294.9) |
| Raw CUDA Stream | 88.3 (85.6–107.0) | 323.7 (318.5–328.4) | 1298.8 (1292.6–1301.3) |
| Kokkos CUDA Stream | 192.9 (189.8–196.2) | 341.3 (339.7–344.0) | 1391.6 (1388.5–1395.1) |
| SushiRuntime scheduler (layer 0) | 123.8 (120.4–180.9) | 413.1 (399.3–519.6) | 2220.1 (1853.0–2416.9) |

`run(1)` per step:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 25.6 (25.5–25.6) | 75.8 (75.8–75.8) | 275.9 (275.9–275.9) |
| Raw CUDA Graph | 74.8 (73.7–77.0) | 259.2 (250.8–265.1) | 995.1 (991.6–1009.5) |
| Taskflow CUDA Graph | 74.3 (72.3–76.0) | 255.6 (251.7–259.7) | 1005.4 (993.2–1012.6) |
| Kokkos Graph | 123.9 (71.6–131.4) | 261.9 (258.6–263.9) | 997.2 (985.5–1006.6) |
| SushiRuntime chain (layer 1) | 92.9 (91.6–95.7) | 326.5 (323.1–332.3) | 1284.0 (1238.5–1298.8) |
| Raw CUDA Stream | 87.8 (86.4–88.8) | 324.2 (320.0–329.6) | 1294.0 (1284.9–1296.8) |
| Kokkos CUDA Stream | 98.9 (97.7–99.7) | 348.6 (345.9–352.1) | 1408.3 (1391.3–1418.5) |
| SushiRuntime scheduler (layer 0) | 263.3 (260.3–266.3) | 764.7 (502.2–794.9) | 2238.9 (1977.1–2593.3) |

SushiRuntime's replay runs W2 3.5 to 3.7 times faster than all three graph runtimes in
`run(steps)`, and 2.9 to 3.6 times in `run(1)`: 269.9 us at W = 256 against 999.2 to 1005.8. The
contenders record the DAG as it is written, W branches into one join, and pay 3.89 to 3.91 us per
node at W = 256 in `run(steps)`. An edge between lanes costs more on this card than a node does, so
the [costed planner](../design/GRAPH_REPLAY/README.md) records W2 on one lane: a chain of W + 1 nodes
that replays at W1's rate, 1.05 to 1.18 us per node.

## W3: 2-D wavefront

A G × G grid in which cell (r, c) sets its 4096 floats to the larger of its top and left
neighbours plus one, ten steps per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 22.6 (22.5–22.7) | 57.3 (57.2–57.4) |
| Raw CUDA Graph | 22.1 (22.0–22.3) | 57.0 (57.0–57.1) |
| Taskflow CUDA Graph | 21.9 (21.9–22.0) | 57.2 (57.1–57.2) |
| Kokkos Graph | 23.9 (23.9–24.0) | 64.4 (64.3–64.5) |
| SushiRuntime chain (layer 1) | 332.1 (328.1–338.5) | 1310.5 (1307.0–1336.0) |
| Raw CUDA Stream | 320.5 (311.6–325.1) | 1298.8 (1293.0–1315.3) |
| Kokkos CUDA Stream | 339.8 (331.1–343.9) | 1368.1 (1362.5–1374.9) |
| SushiRuntime scheduler (layer 0) | 759.1 (502.8–781.6) | 1677.1 (1588.9–2527.0) |

`run(1)` per step:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 28.6 (28.4–28.9) | 63.2 (63.2–63.2) |
| Raw CUDA Graph | 32.1 (31.9–32.9) | 62.3 (62.2–62.7) |
| Taskflow CUDA Graph | 27.1 (27.0–27.1) | 62.3 (62.2–62.6) |
| Kokkos Graph | 29.2 (29.2–29.3) | 69.7 (69.6–69.9) |
| SushiRuntime chain (layer 1) | 336.9 (329.3–339.6) | 1299.5 (1295.3–1302.4) |
| Raw CUDA Stream | 328.1 (325.7–330.9) | 1301.7 (1292.8–1308.1) |
| Kokkos CUDA Stream | 354.0 (349.6–358.1) | 1385.5 (1378.6–1387.8) |
| SushiRuntime scheduler (layer 0) | 417.4 (413.0–540.2) | 3097.6 (2489.9–3404.2) |

SushiRuntime's replay ties raw CUDA Graph and Taskflow on W3 and is 9 to 11% faster than Kokkos Graph
at 16 × 16. In `run(steps)` it runs an 8 × 8 step in 22.6 us and a 16 × 16 step in 57.3, against
raw CUDA Graph's 22.1 and 57.0, Taskflow's 21.9 and 57.2 and Kokkos Graph's 23.9 and 64.4. In `run(1)`
it is 1% above raw CUDA Graph and Taskflow at 16 × 16 and 6% above Taskflow at 8 × 8. A cell
depends on two neighbours, so a graph that keeps every dependency runs the cells of a diagonal at
once, 0.22 us per cell at 16 × 16. The replay times plans of one lane, of a few lanes and with
every edge on its first steps and keeps the fastest ([LANE_RACE.md](../design/GRAPH_REPLAY/LANE_RACE.md)).
A CUDA stream runs the cells in order, and the replay is 11.5 to 23.9 times faster than one.

## W4: rebuild

W1's chain recorded, built and run once, from nothing, every iteration, ten iterations per sample
in the `run(1)` shape. `rebuild` builds from nothing each time. `reuse` may keep what was built:
SushiRuntime's plan cache, and raw CUDA's `cudaGraphExecUpdate` on the kept executable. Taskflow
and Kokkos have no whole-graph update, so they have no `reuse` row. Microseconds per node.

| Runtime | N = 16 | N = 256 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2), rebuild | 5.41 (5.39–5.43) | 3.96 (3.94–3.97) |
| SushiRuntime replay (layer 2), reuse | 1.79 (1.79–1.79) | 1.31 (1.31–1.34) |
| Raw CUDA Graph, rebuild | 3.03 (3.03–3.04) | 2.52 (2.50–2.53) |
| Raw CUDA Graph, reuse | 1.76 (1.75–1.77) | 1.33 (1.33–1.33) |
| Taskflow CUDA Graph, rebuild | 3.12 (3.11–3.15) | 2.56 (2.55–2.57) |
| Kokkos Graph, rebuild | 4.07 (4.06–4.11) | 3.40 (3.39–3.41) |
| SushiRuntime chain (layer 1), rebuild | 6.03 (5.92–6.10) | 5.86 (5.80–5.88) |
| SushiRuntime chain (layer 1), reuse | 5.66 (5.59–5.72) | 5.32 (5.27–5.33) |
| SushiRuntime scheduler (layer 0), rebuild | 12.94 (12.72–13.11) | 19.65 (16.31–24.04) |
| SushiRuntime scheduler (layer 0), reuse | 8.25 (8.10–16.60) | 6.39 (6.23–7.48) |

All four graph runtimes build, record and run a chain of 256 nodes for less than a CUDA stream pays to
launch it: 2.52 us per node on raw CUDA Graph, 2.56 on Taskflow, 3.40 on Kokkos Graph and 3.96 on
SushiRuntime's replay, against 4.84 for raw CUDA Stream on W1. A rebuild on the replay is the slowest of
the four, 1.6 times raw CUDA Graph at N = 256 and 1.8 times at N = 16. A reused plan keeps its
recording when its nodes capture what was recorded (GRAPH_REPLAY phase 19), so the replay runs W4 in
1.31 us per node at N = 256 and 1.79 at N = 16, where raw CUDA Graph's `cudaGraphExecUpdate` takes
1.33 and 1.76. W4's `record` variant, in the same CSV, times the recording and finalize alone:
2.53 us per node at N = 16 and 1.86 at N = 256.
[Where a replayed rebuild spends its time](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md#where-a-replayed-rebuild-spends-its-time)
splits a rebuild into zones, measured with Intel LLVM.

## W5: compute pipeline

Sixteen AXPY stages `out = 2 x + in` over 1,048,576 floats, ping-ponged over two arrays, five steps
per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 231.5 (231.2–233.6) |
| Raw CUDA Graph | 232.2 (232.0–233.0) |
| Taskflow CUDA Graph | 232.7 (231.9–234.1) |
| Kokkos Graph | 240.7 (240.1–241.3) |
| SushiRuntime chain (layer 1) | 259.6 (259.1–260.8) |
| Raw CUDA Stream | 261.1 (260.3–262.6) |
| Kokkos CUDA Stream | 270.9 (269.6–272.4) |
| SushiRuntime scheduler (layer 0) | 319.1 (317.9–321.8) |

`run(1)` per step:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 237.7 (237.3–239.3) |
| Raw CUDA Graph | 237.6 (236.9–238.8) |
| Taskflow CUDA Graph | 237.4 (237.0–238.3) |
| Kokkos Graph | 246.2 (245.4–247.4) |
| SushiRuntime chain (layer 1) | 263.1 (262.2–263.5) |
| Raw CUDA Stream | 264.0 (263.5–265.4) |
| Kokkos CUDA Stream | 274.8 (273.9–280.3) |
| SushiRuntime scheduler (layer 0) | 336.2 (335.0–338.2) |

W5 is bound by memory. A step moves 201 MB, and SushiRuntime's replay moves it in 231.5 us, 870
GB/s against the card's rated 912. The four graph runtimes sit between 231.5 us (SushiRuntime's
replay) and 240.7 us (Kokkos Graph), 4% apart, and the chain layer and the two CUDA streams between
259.6 and 270.9 us.
The kernels differ: SushiRuntime's is compiled by SushiSYCL and launched over a
`sycl::range`, so the SYCL implementation picks its work-group size, as Kokkos picks its own; raw
CUDA and Taskflow launch 256-thread blocks.

## Steps per launch and recording cost

[GRAPH_REPLAY phase 18](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md) records up to 16 nodes of a
replayed plan's steps into one launch, so a `run(steps)` of a one-node plan launches 16 steps at a
time. The rows below add sizes the default table does not run. SushiRuntime alone ran them, on the
test bed right after the two comparisons and with the same build, as
[`results/rtx_3080_ti_windows_steps_per_launch.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_steps_per_launch.csv)
holds them.

W1 on the replay, one `run(steps)` per sample, five runs of 15 samples each. The cells give the
median of the five medians and their range. Microseconds per node, which at N = 1 is per step.

| N | Steps per launch | Median (range) |
| ---: | ---: | ---: |
| 1 | 16 | 1.23 (1.22–1.42) |
| 4 | 4 | 1.15 (1.14–1.19) |
| 16 | 1 | 1.14 (1.14–1.15) |

Every row verified. From N = 16 the plan launches one step at a time, as in W1's table, and `run(1)`
launches one step at a time at every N.

W4's `record` variant builds a new plan every iteration, untimed, and times its first replayed
step, which records and finalizes the command graph, less its second. Ten iterations per sample,
microseconds per node:

| N | Median (quartiles) | One recording |
| ---: | ---: | ---: |
| 1 | 9.08 (8.50–9.35) | 9 us |
| 4 | 5.05 (4.96–5.13) | 20 us |
| 16 | 2.52 (2.51–2.53) | 40 us |
| 64 | 2.01 (2.00–2.02) | 129 us |
| 256 | 1.88 (1.87–1.88) | 481 us |
| 1024 | 2.00 (1.98–2.07) | 2.0 ms |

A recording costs about 2 us per node from 64 nodes to 1024, so its time grows with the node count.
Phase 18's 16-node launch costs 40 us once per plan.

## Where SushiRuntime stands

Each ratio divides SushiRuntime's median by the contender's, over the sizes and both call shapes;
below 1 SushiRuntime is faster. W1, W2, W3 and W5 compare SushiRuntime's replay with each graph.
W4 compares SushiRuntime's fastest row, the replay on a reused plan, with the contender's
rebuild.

| Workload | Against Taskflow | Against Kokkos Graph |
| --- | ---: | ---: |
| W1, N = 1 | 0.28 to 0.92 | 0.93 in `run(1)` |
| W1, N = 16 to 1024 | 1.00 to 1.02 | 0.91 to 0.93 |
| W2 | 0.27 to 0.34 | 0.27 to 0.29 |
| W3 | 1.00 to 1.05 | 0.89 to 0.98 |
| W4 | 0.51 to 0.57 | 0.39 to 0.44 |
| W5 | 1.00 | 0.96 to 0.97 |

The scheduler, layer 0, is slower than SushiRuntime's own chain layer on every row, 1.19 to 3.62
times. [REPLAY_COST_MODEL.md](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md#windows) says why its idle
workers sleep.

## Reproducing built-in benchmarks

Run SushiRuntime's own microbenchmark suite on the active device with:

```bash
sr bench
```

Filtered graph and plan-cycle runs:

```bash
sr bench --filter "*ChainDispatch*:*PlanCycle*:*DynamicGraph*"
```
