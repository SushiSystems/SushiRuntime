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
contender runs, the CSV's columns and the options that run one workload or one size.
[Steps per launch and recording cost](#steps-per-launch-and-recording-cost) adds sizes the default
table does not run, from a CSV of their own.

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
and checks it against an oracle computed on the host. All 182 rows passed.

A cell gives the median and, in parentheses, the lower and upper quartile. Lower is better in every
table.

The same build ran the whole comparison again minutes later, kept as
[`results/rtx_3080_ti_windows_second_run.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_second_run.csv).
Between the two runs the median row moved by 1.1% on a graph path, 3.1% on a CUDA stream or the
chain layer and 9.6% on the scheduler; one row in ten moved by more than 9.1%, 15.8% and 50%. A gap
between two rows narrower than that is not a ranking. An editor and a browser ran on the machine
during both runs.

A sample runs its steps in one of two call shapes. In `run(steps)`, SushiRuntime calls
`Graph::run(steps)` once, and a contender launches every step and synchronizes once. In `run(1)`,
SushiRuntime calls `Graph::run(1)` per step, and a contender launches and synchronizes per step.
The second shape adds a host round trip per step that every runtime pays: at N = 1 it costs a
contender between 4.4 us (raw CUDA Stream) and 5.6 us (Taskflow).

The SushiRuntime rows name their layer: replay is layer 2 (`Graph::allow_replay(true)`), chain is
layer 1, the default, and scheduler is layer 0 (`RuntimeConfig::force_scheduler`). Each row ran on
the layer it asked for. The scheduler's workers sleep when idle, and on Windows a sleep lasts until
the system tick; the rows met a 100 us sleep that lasted 1.5 to 15.5 ms, which is why the
scheduler's quartiles are the widest.

## W1: dependent chain

N single-item kernels, kernel k setting `v[k+1] = v[k] + 1`, with 100, 50, 10 and 5 steps per
sample at N = 1, 16, 256 and 1024. Microseconds per node.

One `run(steps)` per sample:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 1.19 (1.18–1.22) | 1.09 (1.08–1.10) | 0.99 (0.99–1.06) | 1.00 (1.00–1.05) |
| Raw CUDA Graph | 5.02 (4.78–5.20) | 1.13 (1.12–1.13) | 1.02 (1.02–1.02) | 1.03 (1.03–1.09) |
| Taskflow CUDA Graph | 4.94 (4.69–5.77) | 1.13 (1.12–1.50) | 1.11 (1.02–1.14) | 1.09 (1.09–1.10) |
| Kokkos Graph | 5.24 (5.02–5.61) | 1.22 (1.21–1.22) | 1.12 (1.12–1.12) | 1.13 (1.13–1.20) |
| SushiRuntime chain (layer 1) | 6.39 (5.77–7.45) | 7.46 (6.28–8.53) | 6.06 (5.93–6.20) | 6.16 (5.98–6.37) |
| Raw CUDA Stream | 4.99 (4.87–5.32) | 5.00 (4.85–5.35) | 4.97 (4.88–5.33) | 5.16 (5.06–5.28) |
| Kokkos CUDA Stream | 5.42 (5.24–5.92) | 5.87 (5.75–6.02) | 5.44 (5.32–5.60) | 5.76 (5.55–5.85) |
| SushiRuntime scheduler (layer 0) | 20.40 (19.66–23.42) | 23.14 (10.07–28.28) | 9.33 (8.90–10.95) | 8.91 (8.26–9.28) |

`run(1)` per step:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 10.21 (9.55–10.33) | 1.49 (1.49–1.52) | 1.02 (1.02–1.15) | 1.00 (1.00–1.06) |
| Raw CUDA Graph | 10.34 (9.74–10.64) | 1.53 (1.49–1.57) | 1.05 (1.04–1.06) | 1.04 (1.04–1.07) |
| Taskflow CUDA Graph | 10.51 (9.96–10.93) | 1.86 (1.53–2.11) | 1.13 (1.05–1.15) | 1.09 (1.09–1.10) |
| Kokkos Graph | 9.78 (9.20–9.92) | 1.62 (1.61–1.76) | 1.15 (1.15–1.20) | 1.18 (1.14–1.22) |
| SushiRuntime chain (layer 1) | 12.84 (11.21–13.79) | 6.36 (6.24–6.43) | 6.21 (6.09–6.82) | 6.30 (6.03–6.53) |
| Raw CUDA Stream | 9.39 (8.97–9.74) | 5.40 (5.30–5.64) | 5.19 (4.97–5.41) | 5.20 (5.11–5.27) |
| Kokkos CUDA Stream | 9.91 (9.59–10.76) | 6.01 (5.73–6.22) | 5.81 (5.54–5.96) | 5.64 (5.51–5.94) |
| SushiRuntime scheduler (layer 0) | 148.00 (46.39–212.58) | 14.17 (12.26–28.09) | 8.96 (8.59–9.79) | 9.16 (8.58–10.52) |

In `run(steps)` a one-node step costs 1.19 us on SushiRuntime's replay, against 4.94 to 5.24 us
on the three graph runtimes. [Phase 18](#steps-per-launch-and-recording-cost) records 16 steps into
one launch, while a contender launches one graph per step, as the workload defines it. In `run(1)`
every runtime launches per step, and the four sit between 9.78 us (Kokkos Graph) and 10.51 us
(Taskflow). From N = 16 the replay's median is 2 to 3% below raw CUDA Graph's in all six cells and
3 to 20% below Taskflow's and Kokkos Graph's: at N = 256 a node costs 0.99 us against 1.02, 1.11
and 1.12.

Without a graph, SushiRuntime's chain layer pays 1.0 to 1.1 us per node above raw CUDA Stream at
N = 256 and 1024, and 7 to 12% above Kokkos CUDA Stream. That is what the chain layer and SYCL add
to a `cudaLaunchKernel`; how it splits between the two has not been measured. At N = 1 and 16 the
chain rows spread wider than that gap.

## W2: fork-join fan-out

W single-item branches `b[i] = in[i] + 1`, then one single-item join summing `b`, ten steps per
sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 19.1 (19.1–19.1) | 66.4 (66.4–66.9) | 258.8 (258.2–258.9) |
| Raw CUDA Graph | 69.9 (68.2–72.5) | 256.9 (250.6–264.0) | 1031.4 (1014.8–1060.3) |
| Taskflow CUDA Graph | 69.4 (67.8–71.4) | 300.1 (276.8–353.7) | 1184.1 (1133.2–1244.2) |
| Kokkos Graph | 69.8 (68.3–70.5) | 274.1 (266.2–280.1) | 983.9 (952.7–1032.2) |
| SushiRuntime chain (layer 1) | 95.4 (93.6–104.8) | 398.2 (389.8–415.7) | 1543.0 (1521.5–1558.7) |
| Raw CUDA Stream | 86.4 (82.2–96.4) | 339.6 (328.2–358.7) | 1354.9 (1305.6–1384.6) |
| Kokkos CUDA Stream | 92.9 (87.5–96.4) | 356.7 (347.1–369.6) | 1764.8 (1630.2–1852.6) |
| SushiRuntime scheduler (layer 0) | 286.2 (152.2–574.8) | 924.6 (666.9–1176.3) | 3661.1 (3365.2–4163.2) |

`run(1)` per step:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 25.1 (25.0–25.2) | 72.8 (72.7–73.6) | 265.4 (265.0–266.1) |
| Raw CUDA Graph | 72.6 (71.5–74.3) | 260.4 (254.1–274.1) | 1046.9 (1024.3–1069.8) |
| Taskflow CUDA Graph | 79.9 (74.3–87.1) | 306.8 (284.0–341.9) | 1028.8 (1007.7–1059.5) |
| Kokkos Graph | 73.2 (71.7–78.8) | 323.1 (288.2–372.3) | 1153.7 (1104.8–1198.5) |
| SushiRuntime chain (layer 1) | 109.8 (105.9–119.0) | 389.6 (383.7–406.8) | 1567.7 (1541.2–1641.6) |
| Raw CUDA Stream | 92.4 (90.7–94.7) | 352.7 (339.8–369.1) | 1319.8 (1300.2–1376.5) |
| Kokkos CUDA Stream | 97.2 (94.9–104.4) | 362.4 (356.6–363.7) | 1708.8 (1648.1–1962.9) |
| SushiRuntime scheduler (layer 0) | 330.8 (249.6–626.5) | 966.9 (661.9–1337.7) | 3498.2 (2865.1–3610.9) |

SushiRuntime's replay runs W2 3.6 to 4.6 times faster than all three graph runtimes in
`run(steps)`, and 2.9 to 4.4 times in `run(1)`: 258.8 us at W = 256 against 983.9 to 1184.1. Its
plan puts the branches and the join on one in-order queue, so the recording is a chain of W + 1
nodes and replays at W1's rate, 1.01 to 1.12 us per node. The contenders record the DAG as it is
written, W branches into one join, and pay 3.83 to 4.62 us per node. The table cannot say whether
the join's in-degree or the branch count costs them that; the probe of phase 17 separates the two.

## W3: 2-D wavefront

A G × G grid in which cell (r, c) sets its 4096 floats to the larger of its top and left
neighbours plus one, ten steps per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 74.9 (74.4–75.1) | 321.0 (292.3–343.8) |
| Raw CUDA Graph | 21.9 (21.9–22.2) | 57.8 (57.4–58.1) |
| Taskflow CUDA Graph | 22.6 (22.4–23.0) | 57.3 (57.2–57.4) |
| Kokkos Graph | 24.0 (24.0–24.1) | 64.8 (64.8–64.9) |
| SushiRuntime chain (layer 1) | 487.0 (460.4–500.0) | 1660.0 (1644.8–1695.9) |
| Raw CUDA Stream | 326.6 (318.4–343.2) | 1330.8 (1272.6–1388.1) |
| Kokkos CUDA Stream | 404.7 (375.2–435.3) | 1589.6 (1506.9–1612.7) |
| SushiRuntime scheduler (layer 0) | 764.3 (697.0–1489.0) | 4179.3 (3589.0–4591.2) |

`run(1)` per step:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 80.4 (80.3–80.7) | 299.1 (298.4–300.5) |
| Raw CUDA Graph | 27.4 (27.3–27.4) | 63.7 (63.1–64.3) |
| Taskflow CUDA Graph | 27.6 (27.5–28.7) | 63.3 (62.9–66.5) |
| Kokkos Graph | 29.9 (29.7–30.0) | 70.4 (70.4–70.7) |
| SushiRuntime chain (layer 1) | 517.5 (493.9–537.7) | 1682.8 (1661.9–1725.1) |
| Raw CUDA Stream | 347.0 (329.1–365.6) | 1482.7 (1349.7–1551.4) |
| Kokkos CUDA Stream | 439.7 (390.7–466.9) | 1385.4 (1335.8–1413.1) |
| SushiRuntime scheduler (layer 0) | 1220.3 (862.4–1531.8) | 4278.7 (3418.9–4621.3) |

The graph runtimes win W3. Raw CUDA Graph and Taskflow run an 8 × 8 step in 21.9 to 22.6 us and a
16 × 16 step in 57.3 to 57.8 us; SushiRuntime's replay takes 74.9 and 321.0. A cell depends on two
neighbours, so a CUDA graph runs the cells of a diagonal at once, 0.22 us per cell at 16 × 16.
SushiRuntime records the plan as one chain and runs the cells one after another, 1.17 to 1.26 us
per cell. Phase 17 records a plan on several lanes when its cost model predicts a shorter step. A
CUDA stream also runs the cells in order, and the replay is 4.1 to 5.0 times faster than one.

## W4: rebuild

W1's chain recorded, built and run once, from nothing, every iteration, ten iterations per sample
in the `run(1)` shape. `rebuild` builds from nothing each time. `reuse` may keep what was built:
SushiRuntime's plan cache, and raw CUDA's `cudaGraphExecUpdate` on the kept executable. Taskflow
and Kokkos have no whole-graph update, so they have no `reuse` row. Microseconds per node.

| Runtime | N = 16 | N = 256 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2), rebuild | 8.90 (8.72–9.64) | 11.79 (11.60–12.07) |
| SushiRuntime replay (layer 2), reuse | 7.43 (7.36–7.98) | 10.59 (10.53–10.65) |
| Raw CUDA Graph, rebuild | 3.50 (3.20–5.62) | 2.86 (2.65–2.89) |
| Raw CUDA Graph, reuse | 1.81 (1.79–1.96) | 1.37 (1.35–1.41) |
| Taskflow CUDA Graph, rebuild | 3.38 (3.10–3.62) | 2.63 (2.58–2.71) |
| Kokkos Graph, rebuild | 4.02 (3.99–4.06) | 3.51 (3.43–3.58) |
| SushiRuntime chain (layer 1), rebuild | 7.36 (7.13–8.91) | 7.58 (7.45–7.69) |
| SushiRuntime chain (layer 1), reuse | 6.57 (6.49–7.13) | 6.47 (6.37–6.74) |
| SushiRuntime scheduler (layer 0), rebuild | 33.17 (32.73–36.17) | 14.64 (13.90–18.65) |
| SushiRuntime scheduler (layer 0), reuse | 13.57 (11.65–23.37) | 9.83 (9.21–14.34) |

The three graph runtimes build, instantiate and run a chain for less than a CUDA stream pays to
launch it: 2.86 us per node at N = 256 on raw CUDA Graph, 2.63 on Taskflow and 3.51 on Kokkos
Graph, against 4.97 for raw CUDA Stream on W1. SushiRuntime's fastest row is its chain layer on a
reused plan, 6.47 us per node; running the nodes at the chain layer's launch rate costs more than a
contender's whole iteration. The replay layer is slower than the chain here. A reused plan records
and finalizes its command graph again every iteration, 10.59 us per node, which phase 19 removes; a
rebuilt one costs 11.79. W4's `record` variant, in the same CSV, times the recording alone: 5.10 us
per node at N = 16 and 7.62 at N = 256. B-230 splits the rest of a rebuild.

## W5: compute pipeline

Sixteen AXPY stages `out = 2 x + in` over 1,048,576 floats, ping-ponged over two arrays, five steps
per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 239.1 (238.1–239.7) |
| Raw CUDA Graph | 241.3 (241.0–242.5) |
| Taskflow CUDA Graph | 236.9 (236.5–237.9) |
| Kokkos Graph | 237.5 (236.3–239.6) |
| SushiRuntime chain (layer 1) | 266.9 (265.7–268.7) |
| Raw CUDA Stream | 269.4 (268.1–402.0) |
| Kokkos CUDA Stream | 268.9 (267.9–272.4) |
| SushiRuntime scheduler (layer 0) | 505.5 (352.7–984.3) |

`run(1)` per step:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 245.4 (244.0–246.8) |
| Raw CUDA Graph | 248.4 (247.0–340.2) |
| Taskflow CUDA Graph | 241.4 (241.0–244.1) |
| Kokkos Graph | 242.4 (242.2–244.0) |
| SushiRuntime chain (layer 1) | 272.4 (271.8–310.4) |
| Raw CUDA Stream | 269.3 (268.7–273.1) |
| Kokkos CUDA Stream | 273.3 (272.3–275.5) |
| SushiRuntime scheduler (layer 0) | 391.2 (372.0–479.2) |

W5 is bound by memory. A step moves 201 MB, and SushiRuntime's replay moves it in 239.1 us, 842
GB/s against the card's rated 912. The four graph runtimes sit between 236.9 us (Taskflow) and
241.3 us (raw CUDA Graph), 1.8% apart, and the chain layer and the two CUDA streams between 266.9
and 269.4 us, 1.0% apart; both spreads are inside the run-to-run noise of the method. The kernels
differ: SushiRuntime's is compiled by clang's SYCL compiler and launched over a `sycl::range`, so
the SYCL implementation picks its work-group size, while the contenders' comes from nvcc in
256-thread blocks.

## Steps per launch and recording cost

[GRAPH_REPLAY phase 18](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md) records up to 16 nodes of a
replayed plan's steps into one launch, so a `run(steps)` of a one-node plan launches 16 steps at a
time. The rows below add sizes the default table does not run. SushiRuntime alone ran them, on the
test bed in Release with DPC++ libsycl 8.0.0 (compiler 20251229) under WDDM, in a session of their
own the same day, as
[`results/rtx_3080_ti_windows_steps_per_launch.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_steps_per_launch.csv)
holds them.

W1 on the replay, one `run(steps)` per sample, five runs of 15 samples each. The cells give the
median of the five medians and their range. Microseconds per node, which at N = 1 is per step.

| N | Steps per launch | Median (range) |
| ---: | ---: | ---: |
| 1 | 16 | 1.19 (1.18–1.20) |
| 4 | 4 | 1.09 (1.09–1.09) |
| 16 | 1 | 1.08 (1.08–1.08) |

Every row verified. From N = 16 the plan launches one step at a time, as in W1's table, and `run(1)`
launches one step at a time at every N.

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
once per plan.

## Where SushiRuntime stands

Each ratio divides SushiRuntime's median by the contender's, over the sizes and both call shapes;
below 1 SushiRuntime is faster. W1, W2, W3 and W5 compare SushiRuntime's replay with each graph.
W4 compares SushiRuntime's fastest row, the chain layer on a reused plan, with the contender's
rebuild.

| Workload | Against Taskflow | Against Kokkos Graph | Work on the gap |
| --- | ---: | ---: | --- |
| W1, N = 1 | 0.24 to 0.97 | 0.23 to 1.04 | |
| W1, N = 16 to 1024 | 0.80 to 0.97 | 0.85 to 0.92 | |
| W2 | 0.22 to 0.31 | 0.23 to 0.34 | |
| W3 | 2.92 to 5.60 | 2.69 to 4.95 | GRAPH_REPLAY phase 17 |
| W4 | 1.94 to 2.46 | 1.64 to 1.84 | GRAPH_REPLAY phase 19, B-230 |
| W5 | 1.01 to 1.02 | 1.01 | |

The scheduler, layer 0, is slower than SushiRuntime's own chain layer on every row, 1.4 to 11.5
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
