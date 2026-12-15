# Benchmarks

**Describes:** `applications/benchmarks/graph_runtimes/`

SushiRuntime against raw CUDA, Taskflow and Kokkos on five GPU workloads, on Windows. Every number
below is one row of one CSV, written on 2026-12-15 by the comparison that lives in the repository:

```bash
sr bench graph_runtimes --contenders -- --csv graph_runtimes.csv
```

The CSV is kept as
[`results/rtx_3080_ti_windows.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows.csv),
with each row's 95th percentile, minimum, maximum and the sleep it met. The comparison's
[README](../../applications/benchmarks/graph_runtimes/README.md) holds the harness, the code each
contender runs, the CSV's columns and the options that run one workload or one size. The rows of
[After GRAPH_REPLAY phase 18](#after-graph_replay-phase-18) come from a second CSV, written later
that day.

## Test bed

| Component | Configuration |
| --- | --- |
| GPU | NVIDIA GeForce RTX 3080 Ti (SM 8.6, 80 SMs), driver CUDA 13.5 under WDDM, hardware-accelerated GPU scheduling on |
| CPU | AMD Ryzen 5 7600X, 12 logical processors |
| Host OS | Windows 10 IoT Enterprise LTSC 2021, build 19044, power scheme High performance |
| SushiRuntime | 0.8.1, Release (`-O3 -DNDEBUG`), Intel LLVM SYCL clang++ 21.0.0, CUDA backend for SM 8.6 |
| Raw CUDA | CUDA 12.6 runtime; nvcc 12.6.20 with MSVC 19.44 as host compiler, Release, C++20, `native` architecture |
| Taskflow | 4.1.0 (`4d760c4`), its CUDA graph interface, compiled as raw CUDA is |
| Kokkos | 5.3.99 (`b037a50`), static Release build with the CUDA backend for SM 8.6, compiled as raw CUDA is |

## Method

Each row runs in a process of its own. The program lists the rows its options select and the CLI
starts it once per row, so every row begins on a new CUDA context in the GPU's P2 state; the
comparison's README gives the clock trace that made this the rule. A row builds its arrays, and its
graph on a graph path, untimed. It then runs three warm-up samples and times 15 with
`std::chrono::steady_clock`, each sample ending with the device idle. Last, it reads the output back
and checks it against an oracle computed on the host. All 180 rows passed.

A cell gives the median and, in parentheses, the lower and upper quartile. Lower is better in every
table.

A sample runs its steps in one of two call shapes. In `run(steps)`, SushiRuntime calls
`Graph::run(steps)` once, and a contender launches every step and synchronizes once. In `run(1)`,
SushiRuntime calls `Graph::run(1)` per step, and a contender launches and synchronizes per step.
The second shape adds a host round trip per step that every runtime pays: at N = 1 it costs between
3.8 us (Kokkos Graph) and 5.9 us (raw CUDA Graph).

The SushiRuntime rows name their layer: replay is layer 2 (`Graph::allow_replay(true)`), chain is
layer 1, the default, and scheduler is layer 0 (`RuntimeConfig::force_scheduler`). Each row ran on
the layer it asked for. The scheduler's workers sleep when idle, and on Windows a sleep lasts until
the system tick; the rows met a 100 us sleep that lasted 15.7 to 24.3 ms, which is why the
scheduler's quartiles are the widest.

## W1: dependent chain

N single-item kernels, kernel k setting `v[k+1] = v[k] + 1`, with 100, 50, 10 and 5 steps per
sample at N = 1, 16, 256 and 1024. Microseconds per node.

One `run(steps)` per sample:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 5.23 (5.03–5.30) | 1.10 (1.10–1.11) | 0.99 (0.99–0.99) | 0.99 (0.99–0.99) |
| Raw CUDA Graph | 4.61 (4.34–5.05) | 1.14 (1.14–1.15) | 1.03 (1.02–1.03) | 1.03 (1.03–1.03) |
| Taskflow CUDA Graph | 4.61 (4.26–5.12) | 1.13 (1.13–1.14) | 1.02 (1.02–1.02) | 1.03 (1.03–1.03) |
| Kokkos Graph | 4.88 (4.53–5.06) | 1.21 (1.21–1.22) | 1.11 (1.11–1.11) | 1.13 (1.13–1.13) |
| SushiRuntime chain (layer 1) | 5.79 (5.63–5.99) | 5.71 (5.54–5.81) | 5.56 (5.53–5.63) | 5.72 (5.61–6.03) |
| Raw CUDA Stream | 4.78 (4.69–4.91) | 4.72 (4.67–4.79) | 4.76 (4.73–4.79) | 4.77 (4.73–4.79) |
| Kokkos CUDA Stream | 5.77 (5.64–5.90) | 5.71 (5.60–5.73) | 5.59 (5.53–5.64) | 5.55 (5.41–5.60) |
| SushiRuntime scheduler (layer 0) | 17.78 (17.72–18.50) | 14.16 (8.96–18.44) | 7.89 (7.76–10.80) | 7.86 (7.71–8.01) |

`run(1)` per step:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 10.99 (10.48–11.23) | 1.51 (1.51–1.51) | 1.02 (1.02–1.02) | 1.00 (1.00–1.00) |
| Raw CUDA Graph | 10.55 (10.47–10.64) | 1.50 (1.50–1.51) | 1.05 (1.05–1.05) | 1.04 (1.04–1.04) |
| Taskflow CUDA Graph | 10.31 (7.61–562.92) | 1.47 (1.47–1.48) | 1.04 (1.04–1.04) | 1.04 (1.04–1.04) |
| Kokkos Graph | 8.69 (8.35–9.44) | 1.62 (1.58–1.82) | 1.14 (1.14–1.14) | 1.13 (1.13–1.13) |
| SushiRuntime chain (layer 1) | 11.46 (11.07–11.60) | 6.19 (6.08–6.37) | 5.72 (5.61–5.85) | 5.95 (5.82–6.03) |
| Raw CUDA Stream | 10.01 (9.82–10.17) | 5.12 (5.09–5.16) | 4.80 (4.75–4.84) | 4.77 (4.76–4.80) |
| Kokkos CUDA Stream | 9.94 (9.48–10.68) | 5.91 (5.89–5.96) | 5.58 (5.53–5.64) | 5.59 (5.54–5.65) |
| SushiRuntime scheduler (layer 0) | 43.46 (42.02–46.42) | 10.20 (10.00–10.42) | 8.74 (7.99–10.50) | 8.79 (8.16–10.58) |

From N = 16, SushiRuntime's replay is the fastest of the four graph runtimes in `run(steps)`. At
N = 256 a replayed node costs 0.99 us against 1.02 on Taskflow, 1.03 on raw CUDA Graph and 1.11 on
Kokkos Graph, and the quartiles do not overlap. In `run(1)` at N = 16 Taskflow and raw CUDA Graph
lead, 1.47 and 1.50 us against 1.51. At N = 1 a replayed step costs 5.23 us: 0.62 us above raw
CUDA Graph and Taskflow, 0.35 us above Kokkos Graph. SYCL's graph submit holds 0.5 us of that gap
([REPLAY_COST_MODEL.md](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md), phase 16); phase 18 launches
several steps at once instead, and [its rows](#after-graph_replay-phase-18) replace this cell for
`run(steps)`.

Without a graph, SushiRuntime's chain layer runs at Kokkos CUDA Stream's rate, 5.56 against 5.59 us
per node at N = 256, and 0.8 to 1.0 us per node above raw CUDA Stream. That is what the chain layer
and SYCL add to a `cudaLaunchKernel`; how it splits between the two has not been measured.

## W2: fork-join fan-out

W single-item branches `b[i] = in[i] + 1`, then one single-item join summing `b`, ten steps per
sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 19.7 (19.6–19.7) | 68.3 (68.3–68.4) | 260.4 (260.4–260.4) |
| Raw CUDA Graph | 68.6 (67.5–69.0) | 254.9 (253.1–264.2) | 994.9 (987.2–1000.6) |
| Taskflow CUDA Graph | 69.5 (67.2–70.6) | 260.0 (256.4–264.1) | 1003.2 (994.6–1006.8) |
| Kokkos Graph | 69.9 (68.8–71.9) | 259.8 (257.7–263.8) | 984.4 (973.6–1018.8) |
| SushiRuntime chain (layer 1) | 116.8 (103.9–209.4) | 369.4 (367.0–372.0) | 1466.0 (1438.7–1474.5) |
| Raw CUDA Stream | 82.8 (79.2–85.3) | 308.4 (307.0–310.3) | 1228.5 (1219.7–1235.6) |
| Kokkos CUDA Stream | 97.0 (95.0–98.5) | 367.5 (363.6–370.2) | 1430.0 (1412.8–1447.7) |
| SushiRuntime scheduler (layer 0) | 178.6 (153.5–183.6) | 945.9 (721.4–1123.0) | 2728.8 (2265.6–3096.8) |

`run(1)` per step:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 25.5 (25.5–26.2) | 74.6 (74.6–74.7) | 266.8 (266.8–266.8) |
| Raw CUDA Graph | 73.9 (72.2–75.5) | 259.0 (252.8–263.1) | 1006.2 (996.7–1015.4) |
| Taskflow CUDA Graph | 75.5 (73.8–76.2) | 258.7 (253.4–261.0) | 1009.7 (999.9–1015.1) |
| Kokkos Graph | 76.7 (69.3–79.9) | 256.9 (255.5–260.1) | 1001.7 (993.2–1003.6) |
| SushiRuntime chain (layer 1) | 107.8 (104.7–108.8) | 372.0 (367.7–376.3) | 1489.1 (1482.5–1522.5) |
| Raw CUDA Stream | 88.4 (87.7–88.9) | 318.2 (317.2–324.9) | 1237.8 (1231.3–1248.2) |
| Kokkos CUDA Stream | 101.0 (98.7–103.5) | 368.9 (367.4–376.2) | 1438.7 (1434.4–1448.1) |
| SushiRuntime scheduler (layer 0) | 219.1 (192.6–324.3) | 1006.1 (638.5–1164.5) | 2990.2 (2401.2–4257.4) |

SushiRuntime's replay runs W2 3.5 to 3.9 times faster than all three graph runtimes in
`run(steps)`, and 2.9 to 3.8 times in `run(1)`: 260.4 us at W = 256 against 984.4 to 1003.2. Its
plan puts the branches and the join on one in-order queue, so the recording is a chain of W + 1
nodes and replays at W1's rate, 1.01 to 1.16 us per node. The contenders record the DAG as it is
written, W branches into one join, and pay 3.87 to 4.03 us per node. The table cannot say whether
the join's in-degree or the branch count costs them that; the probe of phase 17 separates the two.

## W3: 2-D wavefront

A G × G grid in which cell (r, c) sets its 4096 floats to the larger of its top and left
neighbours plus one, ten steps per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 74.1 (74.1–74.2) | 291.7 (291.6–291.9) |
| Raw CUDA Graph | 21.8 (21.8–21.9) | 57.4 (57.3–57.4) |
| Taskflow CUDA Graph | 21.9 (21.9–21.9) | 57.3 (57.2–57.3) |
| Kokkos Graph | 23.9 (23.9–24.0) | 64.6 (64.5–65.0) |
| SushiRuntime chain (layer 1) | 394.8 (391.6–398.9) | 1606.7 (1594.8–1616.6) |
| Raw CUDA Stream | 333.7 (323.3–335.4) | 1208.0 (1203.4–1216.0) |
| Kokkos CUDA Stream | 346.2 (343.6–348.0) | 1357.1 (1355.2–1370.5) |
| SushiRuntime scheduler (layer 0) | 511.9 (497.9–531.3) | 2955.0 (2417.5–3967.3) |

`run(1)` per step:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 80.5 (80.4–80.5) | 298.2 (298.1–298.2) |
| Raw CUDA Graph | 27.5 (27.5–27.6) | 62.9 (62.9–63.0) |
| Taskflow CUDA Graph | 32.5 (32.1–33.6) | 62.7 (62.6–62.7) |
| Kokkos Graph | 29.5 (29.5–29.5) | 70.1 (70.1–70.2) |
| SushiRuntime chain (layer 1) | 409.0 (407.1–418.6) | 1585.3 (1579.8–1594.7) |
| Raw CUDA Stream | 314.6 (307.3–317.9) | 1228.1 (1224.4–1236.5) |
| Kokkos CUDA Stream | 353.1 (348.0–355.4) | 1359.8 (1333.4–1365.8) |
| SushiRuntime scheduler (layer 0) | 585.5 (533.6–596.4) | 3655.6 (2586.5–5151.9) |

The graph runtimes win W3. Raw CUDA Graph and Taskflow run an 8 × 8 step in 21.8 us and a 16 × 16
step in 57.3 to 57.4 us; SushiRuntime's replay takes 74.1 and 291.7. A cell depends on two
neighbours, so a CUDA graph runs the cells of a diagonal at once, 0.22 us per cell at 16 × 16.
SushiRuntime records the plan as one chain and runs the cells one after another, 1.14 us per cell.
Phase 17 records a plan on several lanes when its cost model predicts a shorter step. A CUDA
stream also runs the cells in order, and the replay is 4.1 to 4.5 times faster than one.

## W4: rebuild

W1's chain recorded, built and run once, from nothing, every iteration, ten iterations per sample
in the `run(1)` shape. `rebuild` builds from nothing each time. `reuse` may keep what was built:
SushiRuntime's plan cache, and raw CUDA's `cudaGraphExecUpdate` on the kept executable. Taskflow
and Kokkos have no whole-graph update, so they have no `reuse` row. Microseconds per node.

| Runtime | N = 16 | N = 256 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2), rebuild | 8.60 (8.55–8.67) | 10.84 (10.79–10.90) |
| SushiRuntime replay (layer 2), reuse | 7.19 (7.16–7.27) | 9.56 (9.53–9.58) |
| Raw CUDA Graph, rebuild | 3.01 (2.99–3.07) | 2.48 (2.47–2.49) |
| Raw CUDA Graph, reuse | 1.81 (1.81–1.84) | 1.33 (1.33–1.34) |
| Taskflow CUDA Graph, rebuild | 3.01 (3.00–3.04) | 2.52 (2.50–2.53) |
| Kokkos Graph, rebuild | 4.04 (4.01–4.10) | 3.38 (3.36–3.41) |
| SushiRuntime chain (layer 1), rebuild | 7.17 (7.11–7.32) | 6.75 (6.71–6.81) |
| SushiRuntime chain (layer 1), reuse | 6.75 (6.62–6.84) | 5.85 (5.83–5.88) |
| SushiRuntime scheduler (layer 0), rebuild | 32.52 (32.03–44.49) | 19.35 (17.54–24.51) |
| SushiRuntime scheduler (layer 0), reuse | 10.62 (10.35–12.96) | 8.27 (8.21–8.40) |

The three graph runtimes build, instantiate and run a chain for less than a CUDA stream pays to
launch it: 2.48 us per node at N = 256 on raw CUDA Graph, 2.52 on Taskflow and 3.38 on Kokkos
Graph, against 4.76 for raw CUDA Stream on W1. SushiRuntime's fastest row is its chain layer on a
reused plan, 5.85 us per node; running the nodes at the chain layer's launch rate costs more than a
contender's whole iteration. The replay layer is slower than the chain here. A reused plan records
and finalizes its command graph again every iteration, 9.56 us per node, which phase 19 removes; a
rebuilt one costs 10.84, and B-230 splits that cost.

## W5: compute pipeline

Sixteen AXPY stages `out = 2 x + in` over 1,048,576 floats, ping-ponged over two arrays, five steps
per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 240.3 (239.6–241.8) |
| Raw CUDA Graph | 238.5 (238.1–239.1) |
| Taskflow CUDA Graph | 235.2 (234.7–237.3) |
| Kokkos Graph | 236.4 (235.8–237.3) |
| SushiRuntime chain (layer 1) | 267.6 (267.4–269.0) |
| Raw CUDA Stream | 265.6 (265.3–266.2) |
| Kokkos CUDA Stream | 263.2 (262.2–264.1) |
| SushiRuntime scheduler (layer 0) | 356.5 (349.3–2298.9) |

`run(1)` per step:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 245.5 (245.3–246.5) |
| Raw CUDA Graph | 243.8 (243.3–244.8) |
| Taskflow CUDA Graph | 240.3 (239.5–241.6) |
| Kokkos Graph | 261.8 (250.1–265.8) |
| SushiRuntime chain (layer 1) | 273.0 (272.0–275.1) |
| Raw CUDA Stream | 271.3 (271.0–272.2) |
| Kokkos CUDA Stream | 267.5 (266.5–268.3) |
| SushiRuntime scheduler (layer 0) | 367.0 (363.2–462.5) |

W5 is bound by memory. A step moves 201 MB, and SushiRuntime's replay moves it in 240.3 us, 838
GB/s against the card's rated 912. That is 0.8% slower than raw CUDA Graph and 2.2% slower than
Taskflow; the three runtimes that launch the same nvcc kernel spread 1.4% among themselves. The
chain layer is 0.8% slower than raw CUDA Stream and 1.7% slower than Kokkos CUDA Stream. The kernels
differ: SushiRuntime's is compiled by clang's SYCL compiler and launched over a `sycl::range`, so
the SYCL implementation picks its work-group size, while the contenders' comes from nvcc in
256-thread blocks. How the 2.2% splits between kernel and launch has not been measured.

## After GRAPH_REPLAY phase 18

[GRAPH_REPLAY phase 18](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md) records up to 16 nodes of a
replayed plan's steps into one launch, so a `run(steps)` of a one-node plan launches 16 steps at a
time. The rows below ran on the test bed after it, in Release with DPC++ libsycl 8.0.0 (compiler
20251229) under WDDM, as
[`results/rtx_3080_ti_windows_steps_per_launch.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_steps_per_launch.csv)
holds them. The contenders were not run again.

W1 on the replay, one `run(steps)` per sample, five runs of 15 samples each. The cells give the
median of the five medians and their range; before is the same build without phase 18, measured
earlier the same day. Microseconds per node, which at N = 1 is per step.

| N | Steps per launch | Before | After |
| ---: | ---: | ---: | ---: |
| 1 | 16 | 5.26 (4.98–5.44) | 1.19 (1.18–1.20) |
| 4 | 4 | 1.89 (1.76–2.08) | 1.09 (1.09–1.09) |
| 16 | 1 | 1.22 (0.96–1.29) | 1.08 (1.08–1.08) |

Every row verified. At N = 1 a step now costs 1.19 us, against the 4.61 us that raw CUDA Graph and
Taskflow and the 4.88 us that Kokkos Graph took per step in the table above; they launch one graph
per step, as the workload defines it. At N = 16 the plan still launches one step at a time, and its
row stays inside the range it had. `run(1)` is unchanged.

W4's `record` variant builds a new plan every iteration, untimed, and times its first replayed
step, which records and finalizes the command graph, less its second. Ten iterations per sample,
microseconds per node:

| N | Median (quartiles) | One recording |
| ---: | ---: | ---: |
| 1 | 14.63 (13.96–15.43) | 15 us |
| 4 | 7.60 (7.38–8.31) | 30 us |
| 16 | 4.96 (4.87–5.12) | 79 us |
| 64 | 5.21 (5.19–5.29) | 334 us |
| 256 | 8.06 (7.95–8.20) | 2.1 ms |
| 1024 | 20.11 (19.78–20.48) | 20.6 ms |

A recording costs about 5 us per node from 16 to 64 nodes and grows faster than its node count
beyond: 2.5 times the per-node cost at 1024 nodes as at 256. Phase 18's 16-node launch costs 79 us
once per plan. At N = 256 the recording takes 8.06 us per node of the 10.84 a rebuilt plan costs on
the replay in W4's table, measured in another session.

## Where SushiRuntime stands

Each ratio divides SushiRuntime's median by the contender's, over the sizes and both call shapes;
below 1 SushiRuntime is faster. W1, W2, W3 and W5 compare SushiRuntime's replay with each graph.
W4 compares SushiRuntime's fastest row, the chain layer on a reused plan, with the contender's
rebuild.

| Workload | Against Taskflow | Against Kokkos Graph | Work on the gap |
| --- | ---: | ---: | --- |
| W1, N = 1 | 1.07 to 1.14 | 1.07 to 1.27 | `run(1)`; `run(steps)` is at 0.26 and 0.24 [after phase 18](#after-graph_replay-phase-18) |
| W1, N = 16 to 1024 | 0.96 to 1.03 | 0.88 to 0.93 | |
| W2 | 0.26 to 0.34 | 0.26 to 0.33 | |
| W3 | 2.48 to 5.09 | 2.73 to 4.51 | GRAPH_REPLAY phase 17 |
| W4 | 2.24 to 2.32 | 1.67 to 1.73 | GRAPH_REPLAY phase 19, B-230 |
| W5 | 1.02 | 0.94 to 1.02 | |

The scheduler, layer 0, is slower than SushiRuntime's own chain layer on every row, 1.3 to 4.5
times. B-226 measures whether parking its idle workers beats the sleep.

## Reproducing built-in benchmarks

Run SushiRuntime's own microbenchmark suite on the active device with:

```bash
sr bench
```

Filtered graph and plan-cycle runs:

```bash
sr bench --filter "*ChainDispatch*:*PlanCycle*:*FanOut*:*DynamicGraph*"
```
