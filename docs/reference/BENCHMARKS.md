# Benchmarks

**Describes:** `applications/benchmarks/graph_runtimes/`

SushiRuntime against raw CUDA, Taskflow and Kokkos on five GPU workloads, on Windows. Every number
below is one row of one CSV, written on 2026-12-16 by the comparison that lives in the repository:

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
Between the two runs the median row moved by 1.5% on a graph path, 3.0% on a CUDA stream or the
chain layer and 4.1% on the scheduler; one row in ten moved by more than 10.3%, 13.1% and 49.8%. A gap
between two rows narrower than that is not a ranking. An editor and a browser ran on the machine
during both runs.

A sample runs its steps in one of two call shapes. In `run(steps)`, SushiRuntime calls
`Graph::run(steps)` once, and a contender launches every step and synchronizes once. In `run(1)`,
SushiRuntime calls `Graph::run(1)` per step, and a contender launches and synchronizes per step.
The second shape adds a host round trip per step that every runtime pays: at N = 1 it costs raw
CUDA Graph, Kokkos Graph and the two CUDA streams between 4.5 and 5.6 us.

The SushiRuntime rows name their layer: replay is layer 2 (`Graph::allow_replay(true)`), chain is
layer 1, the default, and scheduler is layer 0 (`RuntimeConfig::force_scheduler`). Each row ran on
the layer it asked for. The scheduler's workers sleep when idle, and on Windows a sleep lasts until
the system tick; the rows met a 100 us sleep that lasted 15.6 to 21.4 ms, which is why the
scheduler's quartiles are the widest.

## W1: dependent chain

N single-item kernels, kernel k setting `v[k+1] = v[k] + 1`, with 100, 50, 10 and 5 steps per
sample at N = 1, 16, 256 and 1024. Microseconds per node.

One `run(steps)` per sample:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 1.24 (1.22–1.27) | 1.11 (1.11–1.11) | 0.99 (0.99–0.99) | 1.00 (1.00–1.00) |
| Raw CUDA Graph | 4.55 (4.38–4.63) | 1.15 (1.14–1.15) | 1.03 (1.02–1.03) | 1.03 (1.03–1.03) |
| Taskflow CUDA Graph | 6.96 (6.81–9.29) | 1.12 (1.12–1.13) | 1.02 (1.02–1.02) | 1.03 (1.03–1.03) |
| Kokkos Graph | 5.37 (5.26–5.60) | 1.24 (1.24–1.25) | 1.12 (1.12–1.12) | 1.13 (1.13–1.13) |
| SushiRuntime chain (layer 1) | 7.26 (6.73–12.61) | 5.77 (5.59–5.97) | 6.00 (5.92–6.05) | 5.86 (5.83–5.90) |
| Raw CUDA Stream | 4.83 (4.63–4.99) | 4.80 (4.71–5.03) | 4.89 (4.79–4.95) | 4.91 (4.87–5.04) |
| Kokkos CUDA Stream | 6.18 (5.20–6.64) | 5.38 (5.28–5.52) | 5.47 (5.22–5.72) | 5.61 (5.34–6.00) |
| SushiRuntime scheduler (layer 0) | 18.20 (17.92–235.56) | 8.23 (8.13–8.82) | 7.88 (7.70–10.49) | 7.79 (7.62–9.29) |

`run(1)` per step:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 11.10 (10.43–11.70) | 1.52 (1.52–1.52) | 1.02 (1.02–1.02) | 1.00 (1.00–1.00) |
| Raw CUDA Graph | 9.05 (8.32–10.53) | 1.51 (1.51–1.51) | 1.05 (1.05–1.05) | 1.13 (1.12–1.14) |
| Taskflow CUDA Graph | 8.46 (8.05–8.84) | 1.50 (1.50–1.50) | 1.14 (1.05–1.21) | 1.03 (1.03–1.03) |
| Kokkos Graph | 10.35 (10.14–10.68) | 1.68 (1.66–1.73) | 1.15 (1.15–1.15) | 1.14 (1.13–1.14) |
| SushiRuntime chain (layer 1) | 10.46 (10.41–10.61) | 6.18 (6.12–6.24) | 5.79 (5.75–5.91) | 5.92 (5.90–6.03) |
| Raw CUDA Stream | 10.44 (10.06–10.70) | 5.42 (5.34–5.52) | 4.96 (4.90–5.23) | 4.86 (4.83–4.91) |
| Kokkos CUDA Stream | 10.75 (10.50–10.98) | 6.57 (6.41–7.16) | 5.73 (5.36–6.26) | 5.64 (5.26–5.87) |
| SushiRuntime scheduler (layer 0) | 44.13 (43.08–57.94) | 10.16 (10.08–10.38) | 9.03 (7.96–10.06) | 7.71 (7.67–7.88) |

In `run(steps)` a one-node step costs 1.24 us on SushiRuntime's replay, against 4.55 to 6.96 us
on the three graph runtimes. [Phase 18](#steps-per-launch-and-recording-cost) records 16 steps into
one launch, while a contender launches one graph per step, as the workload defines it. In `run(1)`
every runtime launches per step, and the four sit between 8.46 us (Taskflow) and 11.10 us
(SushiRuntime's replay). The replay's step took 10.21 us in the comparison of 2026-12-15, the
only replay row that grew (B-239). From N = 16 the replay is at or below raw CUDA Graph and Taskflow
in five of the six cells, 0.7 and 1.3% above them in the sixth (N = 16 in `run(1)`), and 9 to 12% below
Kokkos Graph: at N = 256 in `run(steps)` a node costs 0.99 us against 1.03, 1.02 and 1.12.

Without a graph, SushiRuntime's chain layer pays 0.8 to 1.1 us per node above raw CUDA Stream at
N = 256 and 1024, and 1 to 10% above Kokkos CUDA Stream. That is what the chain layer and SYCL add
to a `cudaLaunchKernel`; how it splits between the two has not been measured. At N = 1 and 16 the
chain rows spread wider than that gap.

## W2: fork-join fan-out

W single-item branches `b[i] = in[i] + 1`, then one single-item join summing `b`, ten steps per
sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 19.6 (19.6–19.6) | 68.3 (68.3–68.4) | 260.4 (260.4–260.5) |
| Raw CUDA Graph | 70.6 (68.5–72.9) | 275.3 (266.5–291.6) | 999.1 (991.9–1005.7) |
| Taskflow CUDA Graph | 70.8 (69.2–71.4) | 255.4 (250.6–257.7) | 993.9 (985.6–1018.8) |
| Kokkos Graph | 73.9 (70.5–78.1) | 268.0 (260.9–274.7) | 992.4 (979.7–1001.9) |
| SushiRuntime chain (layer 1) | 100.8 (96.5–102.5) | 375.7 (372.1–388.0) | 1530.2 (1463.2–1548.7) |
| Raw CUDA Stream | 93.0 (82.6–116.4) | 361.3 (346.3–382.2) | 1235.1 (1229.7–1237.4) |
| Kokkos CUDA Stream | 93.9 (88.4–101.4) | 365.6 (359.5–378.8) | 1456.2 (1415.8–1595.0) |
| SushiRuntime scheduler (layer 0) | 149.7 (146.6–161.9) | 686.9 (519.2–1772.2) | 3253.3 (2823.7–3754.1) |

`run(1)` per step:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 25.7 (25.7–25.8) | 74.7 (74.7–74.8) | 266.9 (266.9–267.0) |
| Raw CUDA Graph | 72.0 (70.0–74.4) | 300.4 (278.0–327.6) | 970.3 (967.5–976.3) |
| Taskflow CUDA Graph | 72.2 (69.8–74.8) | 259.8 (255.6–262.0) | 999.5 (994.0–1025.5) |
| Kokkos Graph | 77.6 (73.1–80.4) | 260.9 (253.0–272.3) | 1060.0 (1021.2–1083.3) |
| SushiRuntime chain (layer 1) | 106.7 (104.4–109.1) | 375.1 (370.5–377.8) | 1490.0 (1459.7–1501.5) |
| Raw CUDA Stream | 99.2 (92.6–120.9) | 383.4 (376.5–404.3) | 1285.6 (1258.2–1299.4) |
| Kokkos CUDA Stream | 108.2 (100.3–120.5) | 391.6 (383.3–412.3) | 1302.9 (1291.0–1318.2) |
| SushiRuntime scheduler (layer 0) | 177.9 (175.1–209.1) | 571.3 (550.5–713.6) | 2665.1 (2434.0–2962.3) |

SushiRuntime's replay runs W2 3.6 to 4.0 times faster than all three graph runtimes in
`run(steps)`, and 2.8 to 4.0 times in `run(1)`: 260.4 us at W = 256 against 992.4 to 999.1. The
contenders record the DAG as it is written, W branches into one join, and pay 3.86 to 4.35 us per
node. The probe of phase 17 prices an edge between lanes at 1.7 to 1.8 us and each further lane a
node waits on at 3.2 to 4.6 us on this card, so the costed planner records W2 at W = 256 on one
lane: a chain of W + 1 nodes that replays at W1's rate, 1.01 to 1.15 us per node.

## W3: 2-D wavefront

A G × G grid in which cell (r, c) sets its 4096 floats to the larger of its top and left
neighbours plus one, ten steps per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 38.2 (38.1–38.2) | 99.2 (98.8–99.7) |
| Raw CUDA Graph | 22.4 (22.0–22.5) | 57.8 (57.8–57.9) |
| Taskflow CUDA Graph | 22.0 (22.0–22.5) | 58.5 (58.5–58.7) |
| Kokkos Graph | 24.0 (24.0–24.2) | 64.6 (64.5–64.6) |
| SushiRuntime chain (layer 1) | 404.9 (398.7–410.7) | 1626.4 (1602.6–1645.4) |
| Raw CUDA Stream | 369.1 (346.4–398.0) | 1427.5 (1418.6–1443.0) |
| Kokkos CUDA Stream | 339.8 (334.6–347.5) | 1271.0 (1258.2–1276.6) |
| SushiRuntime scheduler (layer 0) | 515.5 (508.1–582.0) | 3456.0 (2299.3–4396.8) |

`run(1)` per step:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 44.5 (44.4–44.5) | 105.8 (105.3–106.6) |
| Raw CUDA Graph | 27.6 (27.5–27.6) | 63.1 (63.0–63.1) |
| Taskflow CUDA Graph | 32.6 (32.4–34.0) | 68.2 (66.1–73.0) |
| Kokkos Graph | 30.2 (29.8–30.3) | 70.4 (70.4–70.4) |
| SushiRuntime chain (layer 1) | 409.8 (405.5–413.4) | 1657.4 (1617.4–1674.2) |
| Raw CUDA Stream | 370.2 (332.6–380.1) | 1433.2 (1411.4–1513.6) |
| Kokkos CUDA Stream | 374.9 (347.9–383.6) | 1354.6 (1345.1–1358.4) |
| SushiRuntime scheduler (layer 0) | 561.5 (548.7–613.7) | 2723.4 (2434.6–4123.9) |

The graph runtimes win W3. Raw CUDA Graph and Taskflow run an 8 × 8 step in 22.0 to 22.4 us and a
16 × 16 step in 57.8 to 58.5 us in `run(steps)`; SushiRuntime's replay takes 38.2 and 99.2. A cell
depends on two neighbours, so a CUDA graph runs the cells of a diagonal at once, 0.23 us per cell
at 16 × 16. Phase 17's costed planner records the 8 × 8 plan on 5 lanes and the 16 × 16 plan on 8,
0.39 us per cell; on one lane, as the comparison of 2026-12-15 ran it, the replay took 74.9 and
321.0. It stays 1.6 to 1.7 times raw CUDA Graph's step (B-240). A CUDA stream runs the cells in
order, and the replay is 8.3 to 14.4 times faster than one.

## W4: rebuild

W1's chain recorded, built and run once, from nothing, every iteration, ten iterations per sample
in the `run(1)` shape. `rebuild` builds from nothing each time. `reuse` may keep what was built:
SushiRuntime's plan cache, and raw CUDA's `cudaGraphExecUpdate` on the kept executable. Taskflow
and Kokkos have no whole-graph update, so they have no `reuse` row. Microseconds per node.

| Runtime | N = 16 | N = 256 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2), rebuild | 8.89 (8.87–9.02) | 10.30 (10.28–10.32) |
| SushiRuntime replay (layer 2), reuse | 1.80 (1.79–1.80) | 1.27 (1.27–1.27) |
| Raw CUDA Graph, rebuild | 3.09 (3.02–3.56) | 2.55 (2.54–2.56) |
| Raw CUDA Graph, reuse | 1.79 (1.78–1.82) | 1.46 (1.37–1.46) |
| Taskflow CUDA Graph, rebuild | 4.80 (4.27–4.98) | 2.89 (2.86–3.11) |
| Kokkos Graph, rebuild | 4.02 (4.00–4.04) | 3.38 (3.36–3.44) |
| SushiRuntime chain (layer 1), rebuild | 7.10 (6.99–7.20) | 7.07 (7.04–7.11) |
| SushiRuntime chain (layer 1), reuse | 6.77 (6.65–6.81) | 6.26 (6.19–6.30) |
| SushiRuntime scheduler (layer 0), rebuild | 15.38 (15.27–16.40) | 17.92 (14.08–27.06) |
| SushiRuntime scheduler (layer 0), reuse | 10.80 (10.54–11.40) | 8.25 (8.15–8.45) |

The three graph runtimes build, instantiate and run a chain for less than a CUDA stream pays to
launch it: 2.55 us per node at N = 256 on raw CUDA Graph, 2.89 on Taskflow and 3.38 on Kokkos
Graph, against 4.96 for raw CUDA Stream on W1. A reused plan keeps its recording when its nodes
capture what was recorded (GRAPH_REPLAY phase 19), so SushiRuntime's replay on a reused plan runs
W4 in 1.27 us per node at N = 256 and 1.80 at N = 16, where raw CUDA Graph's `cudaGraphExecUpdate`
takes 1.46 and 1.79; the comparison of 2026-12-15 measured 10.59 and 7.43. A rebuilt plan records
and finalizes a new command graph, 10.30 us per node at N = 256, and the finalize is most of it:
[Where a replayed rebuild spends its time](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md#where-a-replayed-rebuild-spends-its-time)
splits it into zones. W4's `record` variant, in the same CSV, times the recording and finalize
alone: 5.01 us per node at N = 16 and 7.68 at N = 256.

## W5: compute pipeline

Sixteen AXPY stages `out = 2 x + in` over 1,048,576 floats, ping-ponged over two arrays, five steps
per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 240.0 (239.8–240.2) |
| Raw CUDA Graph | 241.0 (238.4–303.2) |
| Taskflow CUDA Graph | 242.3 (241.7–243.3) |
| Kokkos Graph | 237.7 (237.0–238.6) |
| SushiRuntime chain (layer 1) | 267.2 (266.0–268.2) |
| Raw CUDA Stream | 268.4 (265.8–329.1) |
| Kokkos CUDA Stream | 265.5 (265.0–266.1) |
| SushiRuntime scheduler (layer 0) | 464.7 (449.0–491.1) |

`run(1)` per step:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 246.0 (245.5–246.3) |
| Raw CUDA Graph | 248.5 (245.6–298.0) |
| Taskflow CUDA Graph | 250.0 (249.0–251.2) |
| Kokkos Graph | 242.8 (242.4–244.4) |
| SushiRuntime chain (layer 1) | 273.2 (272.1–274.9) |
| Raw CUDA Stream | 318.3 (296.1–346.4) |
| Kokkos CUDA Stream | 270.9 (270.1–273.1) |
| SushiRuntime scheduler (layer 0) | 366.2 (364.4–367.7) |

W5 is bound by memory. A step moves 201 MB, and SushiRuntime's replay moves it in 240.0 us, 839
GB/s against the card's rated 912. The four graph runtimes sit between 237.7 us (Kokkos Graph) and
242.3 us (Taskflow), 1.9% apart, and the chain layer and the two CUDA streams between 265.5 and
268.4 us, 1.1% apart; both spreads are inside the run-to-run noise of the method. The kernels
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
W4 compares SushiRuntime's fastest row, the replay on a reused plan, with the contender's
rebuild.

| Workload | Against Taskflow | Against Kokkos Graph | Work on the gap |
| --- | ---: | ---: | --- |
| W1, N = 1 | 0.18 to 1.31 | 0.23 to 1.07 | B-239 |
| W1, N = 16 to 1024 | 0.89 to 1.01 | 0.88 to 0.91 | |
| W2 | 0.26 to 0.36 | 0.25 to 0.33 | |
| W3 | 1.36 to 1.74 | 1.47 to 1.59 | GRAPH_REPLAY phase 17, B-240 |
| W4 | 0.37 to 0.44 | 0.38 to 0.45 | |
| W5 | 0.98 to 0.99 | 1.01 | |

The scheduler, layer 0, is slower than SushiRuntime's own chain layer on every row, 1.27 to 4.22
times. Parking its idle workers in place of the sleep lost on 22 of its 24 rows, a median of 1.73
times ([REPLAY_COST_MODEL.md](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md#windows)), so the sleep
stays.

## Reproducing built-in benchmarks

Run SushiRuntime's own microbenchmark suite on the active device with:

```bash
sr bench
```

Filtered graph and plan-cycle runs:

```bash
sr bench --filter "*ChainDispatch*:*PlanCycle*:*FanOut*:*DynamicGraph*"
```
