# Benchmarks

**Describes:** `applications/benchmarks/graph_runtimes/`

SushiRuntime against raw CUDA, Taskflow and Kokkos on five GPU workloads, on Windows. The program
that compares them is part of this repository, and the numbers in the tables come from the CSV files
it wrote on 2026-12-29:

```bash
export SR_SYCL_TOOLCHAIN=sushisycl SR_SUSHISYCL_ROOT=<SushiSYCL package>
sr build --type release
for round in 1 2 3 4 5; do
    sr bench graph_runtimes --contenders -- --csv graph_runtimes.csv
done
```

| File in `applications/benchmarks/graph_runtimes/results/` | Holds |
| --- | --- |
| [`rtx_3080_ti_windows.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows.csv) | The comparison, five rounds of 210 rows; the tables of W1 to W5 show it |
| [`rtx_3080_ti_windows_dpcpp.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_dpcpp.csv) | SushiRuntime's replay and chain built with DPC++, five rounds, each right after a round of the comparison |
| [`rtx_3080_ti_windows_rebuild.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_rebuild.csv) | W4 with its variant `handed`, five rounds of 38 rows, in a later session of the same day |
| [`rtx_3080_ti_windows_layouts.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_layouts.csv) | The replay of W2 and W3 in eight layouts, three rounds |
| [`rtx_3080_ti_windows_launch_nodes.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_launch_nodes.csv) | The replay of W1 at N = 1 with 1 to 128 nodes a launch, three rounds |
| [`rtx_3080_ti_windows_steps_per_launch.csv`](../../applications/benchmarks/graph_runtimes/results/rtx_3080_ti_windows_steps_per_launch.csv) | The replay of W1 at N = 1, 4 and 16, five rounds, and what a recording costs at six sizes |

A row also holds its 95th percentile, its minimum and maximum, the sleep it met and what the replay
recorded. The comparison's [README](../../applications/benchmarks/graph_runtimes/README.md) has the
harness, the code each contender runs, the CSV's columns and the options that run one workload or
one size.

## Test bed

| Component | Configuration |
| --- | --- |
| GPU | NVIDIA GeForce RTX 3080 Ti (SM 8.6, 80 SMs), driver CUDA 13.5 under WDDM, hardware-accelerated GPU scheduling on, power limit 350 W |
| CPU | AMD Ryzen 5 7600X, 12 logical processors |
| Host OS | Windows 10 IoT Enterprise LTSC 2021, build 19044, power scheme High performance |
| SushiRuntime | commit `d72f03da`, which the rows call 0.12.0, Release (`-O3 -DNDEBUG`), CUDA backend for SM 8.6; commit `20f77c2a` for [one table](#values-handed-over-by-the-first-kernel) |
| SYCL toolchain | SushiSYCL at `1895c2f` over DPC++ 7.2.1 (clang++ 23.1.1); DPC++ alone for [one table](#the-sycl-library-under-the-runtime) |
| Raw CUDA | CUDA 12.6 runtime; nvcc 12.6.20 with MSVC 19.44 as host compiler, Release, C++20, `native` architecture |
| Taskflow | 4.1.0 (`4d760c4`), its CUDA graph interface, compiled as raw CUDA is |
| Kokkos | 5.3.99 (`b037a50`), static Release build with the CUDA backend for SM 8.6, compiled as raw CUDA is |

## Method

Each row runs five times, once a round and each time in a process of its own. The program lists the
rows its options select and the CLI starts it once per row, so every row begins on a new CUDA
context in the GPU's P2 state; the comparison's README gives the clock trace that made this the
rule. A process builds its arrays, and its graph on a graph path, untimed. It then runs 30 warm-up
samples, in which a replay also settles on a layout, and times 15 with `std::chrono::steady_clock`,
each sample ending with the device idle. Last, it reads the output back and checks it against an
oracle computed on the host. All 1801 processes passed.

A cell gives the median of the five processes' medians and, in parentheses, the lowest and the
highest of them. Lower is better in every table.

Half of the processes lie within 0.2% of their row's median on a graph path, 0.6% on a CUDA stream
or the chain layer and 3.0% on the scheduler; one in ten lies further off than 1.7%, 5.5% and 34.7%.
A gap between two rows narrower than that is not a ranking. Two things move a process. The core
clock is not locked, which takes administrator rights. `nvidia-smi`, read five times a second beside
the rounds, caught 985 processes at work: 969 at 1665 MHz, and 16 at 210 to 1755. And the GPU draws
the desktop, whose windows stayed open.

A sample runs its steps in one of two call shapes. In `run(steps)`, SushiRuntime calls
`Graph::run(steps)` once, and a contender launches every step and synchronizes once. In `run(1)`,
SushiRuntime calls `Graph::run(1)` per step, and a contender launches and synchronizes per step, so
every runtime pays a round trip to the device per step.

The SushiRuntime rows name their layer: replay is layer 2 (`Graph::allow_replay(true)`), chain is
layer 1, the default, and scheduler is layer 0 (`RuntimeConfig::force_scheduler`). Each row ran on
the layer it asked for. The scheduler's workers sleep when idle, and on Windows a sleep lasts until
the system tick; the rows met a 100 us sleep that lasted 6.9 to 25.2 ms, which is why the
scheduler's quartiles are the widest.

*Raw CUDA Graph between idle kernels* is the raw CUDA graph with two more kernels of one thread that
do nothing, one before every root and one after every sink. [W2](#w2-fork-join-fan-out) says what
they are for.

## W1: dependent chain

N single-item kernels, kernel k setting `v[k+1] = v[k] + 1`, with 100, 50, 10 and 5 steps per sample
at N = 1, 16, 256 and 1024. Microseconds per node.

One `run(steps)` per sample:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 1.22 (1.20–1.39) | 1.13 (1.12–1.14) | 1.02 (1.01–1.02) | 1.02 (1.02–1.03) |
| Raw CUDA Graph | 4.47 (4.37–4.58) | 1.13 (1.12–1.14) | 1.02 (1.01–1.02) | 1.02 (0.97–1.03) |
| Raw CUDA Graph between idle kernels | 6.02 (5.76–6.11) | 1.22 (1.20–1.22) | 1.02 (1.02–1.02) | 1.02 (1.02–1.03) |
| Taskflow CUDA Graph | 4.41 (4.27–4.72) | 1.13 (1.12–1.14) | 1.02 (1.01–1.02) | 1.02 (1.01–1.03) |
| Kokkos Graph | 4.63 (4.56–4.91) | 1.24 (1.23–1.24) | 1.12 (1.12–1.12) | 1.13 (1.11–1.13) |
| SushiRuntime chain (layer 1) | 4.86 (4.80–5.26) | 4.98 (4.68–5.02) | 4.74 (4.68–4.97) | 4.77 (4.73–5.03) |
| Raw CUDA Stream | 5.05 (4.99–5.10) | 4.99 (4.67–5.02) | 4.63 (4.63–4.99) | 4.97 (4.61–5.00) |
| Kokkos CUDA Stream | 5.52 (5.34–5.70) | 5.45 (5.33–5.48) | 5.38 (4.95–5.52) | 5.23 (4.97–5.43) |
| SushiRuntime scheduler (layer 0) | 16.55 (16.50–17.73) | 6.66 (6.57–8.21) | 6.01 (5.88–6.79) | 6.72 (5.85–7.82) |

`run(1)` per step:

| Runtime | N = 1 | N = 16 | N = 256 | N = 1024 |
| --- | ---: | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 9.19 (8.29–9.65) | 1.49 (1.48–1.50) | 1.04 (1.04–1.04) | 1.02 (0.99–1.03) |
| Raw CUDA Graph | 9.79 (9.77–9.92) | 1.46 (1.46–1.47) | 1.04 (1.03–1.04) | 1.02 (0.97–1.02) |
| Raw CUDA Graph between idle kernels | 9.42 (9.35–9.44) | 1.54 (1.53–1.54) | 1.04 (1.04–1.04) | 1.02 (0.98–1.03) |
| Taskflow CUDA Graph | 9.79 (7.37–9.94) | 1.46 (1.46–1.46) | 1.04 (1.03–1.04) | 1.02 (0.97–1.02) |
| Kokkos Graph | 9.96 (9.76–10.07) | 1.57 (1.56–1.57) | 1.14 (1.14–1.14) | 1.13 (1.03–1.14) |
| SushiRuntime chain (layer 1) | 9.81 (9.68–10.11) | 5.39 (5.36–5.40) | 4.96 (4.74–5.02) | 4.71 (4.66–5.00) |
| Raw CUDA Stream | 9.19 (7.98–9.72) | 5.21 (5.18–5.25) | 4.65 (4.64–5.01) | 4.63 (4.61–4.98) |
| Kokkos CUDA Stream | 9.78 (9.73–9.90) | 5.77 (5.75–5.79) | 5.45 (4.97–5.46) | 5.36 (4.92–5.47) |
| SushiRuntime scheduler (layer 0) | 36.27 (33.48–36.31) | 8.04 (7.92–8.22) | 5.97 (5.81–7.45) | 5.81 (5.65–6.56) |

In `run(steps)` a one-node step costs 1.20 to 1.39 us on SushiRuntime's replay and 4.27 to 4.91 us
on the three graph runtimes, over all processes. The replay [records 16 steps into one
launch](#steps-per-launch-and-recording-cost), while a contender launches one graph per step, as the
workload defines it. In `run(1)` every runtime launches per step, and the replay's 8.29 to 9.65 us
lie within the contenders' 7.37 to 10.07.

From N = 16 a node costs the replay 1.00 to 1.02 times what it costs raw CUDA Graph and Taskflow,
and 0.90 to 0.95 times what it costs Kokkos Graph. Without a graph, the chain layer runs a node at N
= 256 and 1024 in 0.96 to 1.07 times raw CUDA Stream's time.

## W2: fork-join fan-out

W single-item branches `b[i] = in[i] + 1`, then one single-item join summing `b`, ten steps per
sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 9.3 (9.1–9.3) | 16.9 (16.8–17.6) | 47.9 (47.8–47.9) |
| Raw CUDA Graph | 68.7 (67.2–69.7) | 253.5 (250.0–258.6) | 1001.7 (996.3–1010.7) |
| Raw CUDA Graph between idle kernels | 9.7 (9.7–12.4) | 18.1 (18.1–18.1) | 51.8 (51.7–52.0) |
| Taskflow CUDA Graph | 69.2 (66.9–69.8) | 256.0 (253.7–258.1) | 997.4 (995.2–1003.0) |
| Kokkos Graph | 69.5 (67.0–70.7) | 256.9 (253.9–259.0) | 999.0 (995.8–1006.7) |
| SushiRuntime chain (layer 1) | 84.9 (83.1–88.3) | 324.9 (311.9–327.4) | 1220.4 (1210.5–1297.3) |
| Raw CUDA Stream | 84.2 (84.2–87.0) | 325.8 (322.0–327.1) | 1190.7 (1185.0–1284.4) |
| Kokkos CUDA Stream | 93.5 (91.3–95.7) | 355.5 (335.1–357.6) | 1404.5 (1391.3–1406.9) |
| SushiRuntime scheduler (layer 0) | 214.6 (116.7–217.3) | 505.4 (406.1–743.7) | 2313.4 (1932.3–2538.1) |

`run(1)` per step:

| Runtime | W = 16 | W = 64 | W = 256 |
| --- | ---: | ---: | ---: |
| SushiRuntime replay (layer 2) | 15.9 (15.2–16.8) | 23.0 (22.8–23.5) | 53.9 (53.8–54.0) |
| Raw CUDA Graph | 75.8 (71.7–80.8) | 262.8 (254.8–263.9) | 1002.4 (989.5–1005.9) |
| Raw CUDA Graph between idle kernels | 16.7 (15.7–16.8) | 23.4 (23.2–23.4) | 57.0 (56.9–57.1) |
| Taskflow CUDA Graph | 75.4 (73.5–76.4) | 257.4 (254.3–260.1) | 996.4 (992.0–1014.2) |
| Kokkos Graph | 76.2 (73.9–76.5) | 260.6 (255.9–263.4) | 1002.8 (996.4–1004.5) |
| SushiRuntime chain (layer 1) | 93.1 (92.1–94.1) | 331.4 (324.7–337.7) | 1249.3 (1215.5–1297.1) |
| Raw CUDA Stream | 88.1 (87.7–88.5) | 328.6 (309.7–330.6) | 1199.9 (1195.2–1293.1) |
| Kokkos CUDA Stream | 99.2 (98.9–100.0) | 356.9 (354.6–362.6) | 1415.4 (1302.6–1424.7) |
| SushiRuntime scheduler (layer 0) | 136.5 (132.5–255.3) | 426.9 (420.0–783.0) | 1967.2 (1859.9–2150.1) |

The contenders record the graph as the workload states it, W roots into one join, and on this driver
a launch takes about 4 us for every root after the first. At W = 256 that is 1002 us a step on raw
CUDA Graph, 997 on Taskflow and 999 on Kokkos Graph. SushiRuntime's replay puts one kernel that does
nothing before the branches, which leaves the graph one root, and takes 47.9 us: 7 to 21 times less
than the three over the sizes in `run(steps)`, 5 to 19 times in `run(1)`.

Nothing about that kernel belongs to SushiRuntime. Added by hand to the raw CUDA graph, with one
more after the join, it brings the step to 51.8 us, and the replay takes 0.92 to 0.98 times as long
as that graph. What the runtime adds is that it finds the layout by itself, from a price it probes
on the device. [ROOTS_AND_SINKS.md](../design/GRAPH_REPLAY/ROOTS_AND_SINKS.md) measures what a root
costs, and [Layouts of a replay](#layouts-of-a-replay) shows the other ways to record W2.

## W3: 2-D wavefront

A G × G grid in which cell (r, c) sets its 4096 floats to the larger of its top and left neighbours
plus one, ten steps per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 22.4 (22.3–22.6) | 57.5 (57.3–57.6) |
| Raw CUDA Graph | 21.9 (21.8–21.9) | 57.1 (57.1–57.3) |
| Raw CUDA Graph between idle kernels | 23.6 (23.5–23.9) | 58.7 (58.5–58.8) |
| Taskflow CUDA Graph | 21.9 (21.9–21.9) | 57.1 (57.1–57.3) |
| Kokkos Graph | 23.9 (23.9–24.0) | 64.5 (64.4–64.5) |
| SushiRuntime chain (layer 1) | 323.2 (320.6–327.0) | 1222.8 (1210.5–1288.8) |
| Raw CUDA Stream | 322.3 (297.5–331.1) | 1278.3 (1192.2–1284.2) |
| Kokkos CUDA Stream | 344.5 (343.1–349.6) | 1376.1 (1317.4–1377.5) |
| SushiRuntime scheduler (layer 0) | 501.9 (384.8–763.1) | 1973.1 (1515.3–3077.0) |

`run(1)` per step:

| Runtime | 8 × 8 | 16 × 16 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2) | 28.1 (28.1–28.6) | 63.4 (63.2–63.4) |
| Raw CUDA Graph | 26.9 (26.8–31.6) | 62.3 (62.2–62.4) |
| Raw CUDA Graph between idle kernels | 28.6 (28.6–28.7) | 63.8 (63.7–63.9) |
| Taskflow CUDA Graph | 27.0 (26.8–27.0) | 62.3 (62.1–62.4) |
| Kokkos Graph | 29.2 (29.0–29.2) | 69.7 (69.5–69.9) |
| SushiRuntime chain (layer 1) | 327.0 (312.2–328.8) | 1221.2 (1206.0–1293.9) |
| Raw CUDA Stream | 313.8 (304.8–325.4) | 1279.9 (1196.3–1290.7) |
| Kokkos CUDA Stream | 353.0 (349.6–354.2) | 1382.2 (1335.3–1389.8) |
| SushiRuntime scheduler (layer 0) | 427.1 (404.3–529.6) | 2080.3 (1726.4–2484.2) |

A wavefront has one root and one sink, so there is no launch cost to remove, and the replay records
every dependency as an edge, as the contenders do. It takes 1.01 to 1.02 times as long as raw CUDA
Graph and Taskflow at 16 × 16 and 1.02 to 1.04 times at 8 × 8, over both call shapes, and 0.89 to
0.96 times as long as Kokkos Graph. A CUDA stream runs the cells in order, and the replay is 11 to
22 times faster than one.

## W4: rebuild

W1's chain recorded, built and run once, from nothing, every iteration, ten iterations per sample in
the `run(1)` shape. `rebuild` builds from nothing each time. `update` records the same graph with
other values in its kernels, and `reuse` the very same graph; both may keep what was built.
Microseconds per node.

| Runtime | N = 16 | N = 256 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2), rebuild | 5.95 (5.92–6.09) | 3.92 (3.90–3.98) |
| SushiRuntime replay (layer 2), update | 2.66 (2.64–2.73) | 1.94 (1.94–1.95) |
| SushiRuntime replay (layer 2), reuse | 1.77 (1.75–1.81) | 1.30 (1.29–1.30) |
| Raw CUDA Graph, rebuild | 3.06 (3.05–3.06) | 2.50 (2.49–2.51) |
| Raw CUDA Graph, update | 1.91 (1.90–1.91) | 1.43 (1.42–1.43) |
| Raw CUDA Graph, reuse | 1.76 (1.75–1.77) | 1.33 (1.33–1.34) |
| Taskflow CUDA Graph, rebuild | 3.10 (3.08–3.10) | 2.54 (2.53–2.54) |
| Kokkos Graph, rebuild | 4.05 (4.03–4.11) | 3.40 (3.38–3.41) |
| SushiRuntime chain (layer 1), rebuild | 5.81 (5.74–5.85) | 5.76 (5.64–5.95) |
| SushiRuntime chain (layer 1), update | 5.61 (5.57–5.63) | 5.27 (5.20–6.08) |
| SushiRuntime chain (layer 1), reuse | 5.56 (5.54–5.65) | 5.21 (4.91–5.23) |
| SushiRuntime scheduler (layer 0), rebuild | 14.46 (12.85–29.23) | 14.81 (12.67–19.92) |
| SushiRuntime scheduler (layer 0), update | 8.64 (8.13–15.83) | 6.43 (6.22–6.90) |
| SushiRuntime scheduler (layer 0), reuse | 8.16 (8.06–8.36) | 6.44 (6.25–7.81) |

The three variants ask different work of the runtimes. Under `reuse` SushiRuntime compares what the
kernels captured, finds nothing changed and keeps the recording, while raw CUDA builds the graph and
passes it to `cudaGraphExecUpdate` all the same; the replay takes 0.97 to 1.01 times as long. Under
`update` both have to update, and SushiRuntime loses: 2.66 and 1.94 us per node against 1.91 and
1.43, 1.36 to 1.39 times as long. Under `rebuild` it is the slowest of the four graph runtimes, 1.56
to 1.94 times raw CUDA Graph, 1.54 to 1.92 times Taskflow and 1.15 to 1.47 times Kokkos Graph.
Taskflow and Kokkos have no whole-graph update, so a changed capture costs them the rebuild, and the
replay's `update` takes 0.76 to 0.86 and 0.57 to 0.66 times as long as that. [Where a replayed
rebuild spends its
time](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md#where-a-replayed-rebuild-spends-its-time) splits a
rebuild into zones, measured with Intel LLVM.

### Values handed over by the first kernel

`handed` gives the chain other values every iteration and changes no capture. The host writes them
to pinned memory, the graph's first kernel copies them to device memory, and each kernel reads its
own there; the guide shows [how to record
it](../guides/REPLAY_GUIDE.md#give-a-kernel-a-value-that-changes). Every runtime makes its graph
once, untimed, and an iteration writes the values, launches and waits. The graph has N + 1 kernels,
and the row divides by N. All 38 rows of W4 ran again for this table. The 16 medians on graph paths
that the table above also has lie within 2% of it. Microseconds per node:

| Runtime | N = 16 | N = 256 |
| --- | ---: | ---: |
| SushiRuntime replay (layer 2), update | 2.67 (2.66–2.68) | 1.95 (1.94–1.96) |
| SushiRuntime replay (layer 2), handed | 1.64 (1.62–1.69) | 1.06 (1.06–1.07) |
| Raw CUDA Graph, update | 1.88 (1.83–1.91) | 1.41 (1.41–1.42) |
| Raw CUDA Graph, handed | 1.59 (1.58–1.60) | 1.05 (1.05–1.06) |
| Taskflow CUDA Graph, rebuild | 3.10 (3.08–3.11) | 2.54 (2.53–2.55) |
| Taskflow CUDA Graph, handed | 1.60 (1.58–1.60) | 1.05 (1.05–1.06) |
| Kokkos Graph, rebuild | 4.04 (4.03–4.06) | 3.39 (3.36–3.40) |
| Kokkos Graph, handed | 1.72 (1.72–2.01) | 1.15 (1.15–1.16) |

Handed values take the replay 0.61 and 0.54 times as long as changed captures, and raw CUDA 0.84 and
0.74. On Taskflow and Kokkos they stand in for a rebuild and take 0.34 to 0.52 times as long as one.
Under `update` the replay takes 1.42 and 1.38 times as long as raw CUDA in this session, and under
`handed` 1.03 and 1.01 times.

## W5: compute pipeline

Sixteen AXPY stages `out = 2 x + in` over 1,048,576 floats, ping-ponged over two arrays, five steps
per sample. Microseconds per step.

One `run(steps)` per sample:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 231.9 (231.0–236.4) |
| Raw CUDA Graph | 233.1 (232.8–237.2) |
| Raw CUDA Graph between idle kernels | 234.3 (233.9–237.9) |
| Taskflow CUDA Graph | 233.1 (232.6–237.0) |
| Kokkos Graph | 231.6 (230.9–234.5) |
| SushiRuntime chain (layer 1) | 261.1 (260.0–264.6) |
| Raw CUDA Stream | 260.9 (259.4–265.3) |
| Kokkos CUDA Stream | 261.7 (258.8–263.9) |
| SushiRuntime scheduler (layer 0) | 330.2 (320.3–405.5) |

`run(1)` per step:

| Runtime | 2^20 floats |
| --- | ---: |
| SushiRuntime replay (layer 2) | 237.1 (236.5–242.3) |
| Raw CUDA Graph | 237.8 (237.1–241.4) |
| Raw CUDA Graph between idle kernels | 239.0 (238.7–242.9) |
| Taskflow CUDA Graph | 237.6 (237.2–241.7) |
| Kokkos Graph | 236.1 (235.9–239.4) |
| SushiRuntime chain (layer 1) | 268.6 (263.8–273.8) |
| Raw CUDA Stream | 264.2 (263.4–267.2) |
| Kokkos CUDA Stream | 265.0 (264.0–269.4) |
| SushiRuntime scheduler (layer 0) | 344.0 (339.1–463.3) |

W5 is bound by memory. A step moves 201 MB, and SushiRuntime's replay moves it in 231.9 us, 868 GB/s
against the card's rated 912. The graph rows lie between 231.6 and 234.3 us, 1% apart, and the chain
layer and the two CUDA streams between 260.9 and 261.7. The kernels differ: SushiRuntime's is
compiled by SushiSYCL and launched over a `sycl::range`, so the SYCL implementation picks its
work-group size, as Kokkos picks its own; raw CUDA and Taskflow launch 256-thread blocks.

## Layouts of a replay

A replay can record one plan in many ways that leave the same bytes. The cost model prices them and
a [race](../design/GRAPH_REPLAY/LANE_RACE.md) on the plan's own steps checks the price. `--layout`
fixes the choice, which gives an ablation of it:

```bash
sr bench graph_runtimes -- --path replay --layout all --csv layouts.csv
```

*Every edge* records each dependency and nothing else, as the contenders do; K lanes record K chains
with the edges between them; *predicted* takes the layout priced lowest, with no race. Microseconds
per step in `run(steps)`, the median of three rounds and their range:

| Layout | W2, W = 16 | W2, W = 64 | W2, W = 256 | W3, 8 × 8 | W3, 16 × 16 |
| --- | ---: | ---: | ---: | ---: | ---: |
| Raced, the default | 9.2 (9.1–9.4) | 16.9 (16.9–16.9) | 47.9 (47.9–47.9) | 22.6 (22.6–22.7) | 57.3 (57.3–57.5) |
| Predicted, no race | 9.4 (9.4–9.4) | 17.6 (17.6–17.7) | 52.3 (52.2–52.3) | 22.1 (22.1–22.2) | 57.4 (57.3–57.5) |
| Every edge | 70.3 (68.4–70.6) | 255.7 (254.6–258.4) | 997.7 (994.7–1001.4) | 22.3 (22.3–22.3) | 57.4 (57.4–57.6) |
| One lane | 19.8 (19.8–21.6) | 69.1 (69.1–69.1) | 267.2 (267.2–267.2) | 73.0 (73.0–73.0) | 286.0 (286.0–286.6) |
| 2 lanes | 12.4 (12.4–12.4) | 42.0 (42.0–42.1) | 160.5 (160.5–160.6) | 40.6 (40.6–40.6) | 155.2 (155.1–156.2) |
| 4 lanes | 8.9 (8.9–8.9) | 21.8 (21.8–21.8) | 81.5 (81.4–81.5) | 28.5 (28.5–28.5) | 91.3 (91.2–91.3) |
| 8 lanes | 9.4 (9.4–9.4) | 17.7 (17.6–17.7) | 52.3 (52.2–52.3) | 26.5 (25.3–26.5) | 68.2 (68.2–68.3) |
| 16 lanes | 9.3 (9.2–9.3) | 16.9 (16.8–16.9) | 47.9 (47.9–47.9) | 26.5 (26.3–26.6) | 63.6 (63.6–63.8) |

On W2 the default records an idle kernel before the branches and takes 47.9 us at W = 256, where
every edge without it takes 998 and one lane, which needs no planner, 267. The model alone picks
eight lanes there and is 9% slower; the race corrects it. On W3 every edge is the fastest layout at
both sizes, and the best lane count takes 1.11 times as long or more. Over the five columns the
model's pick is at most 9.2% slower than the fastest layout measured and the race's at most 2.5%. No
fixed number of lanes beats the race's pick by more than 2.5%, so on these two workloads the gain
comes from the idle kernel and from keeping every edge, and little of it from choosing a number of
lanes between one and all.

## Steps per launch and recording cost

A `run(steps)` records several steps into one launch, up to 16 nodes ([GRAPH_REPLAY phase
18](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md)). `--launch-nodes` moves that limit. W1 at N = 1 on
the replay, 100 steps per sample, median of three rounds:

| Nodes a launch | 1 | 2 | 4 | 8 | 16 | 32 | 64 | 128 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| Steps a launch | 1 | 2 | 4 | 8 | 16 | 32 | 64 | 1 |
| Microseconds a step | 4.70 | 2.83 | 1.77 | 1.32 | 1.21 | 1.16 | 2.30 | 4.83 |

Sixteen nodes, the default, bring a one-node step from 4.70 us to 1.21, and 32 bring it to 1.16,
another 4%. A sample of 100 steps fills one launch of 64 and runs the other 36 one by one, and it
never fills one of 128, so those two columns lose what the batching gained.

At more nodes a step, fewer steps fit. Five rounds, microseconds per node:

| N | Steps a launch | Median (range) |
| ---: | ---: | ---: |
| 1 | 16 | 1.21 (1.21–1.40) |
| 4 | 4 | 1.13 (1.12–1.14) |
| 16 | 1 | 1.12 (1.12–1.13) |

W4's `record` variant builds a new plan every iteration, untimed, and times its first replayed step,
which records and finalizes the command graph, less its second. Ten iterations per sample,
microseconds per node with the quartiles in parentheses, on the two SYCL libraries of the [next
section](#the-sycl-library-under-the-runtime):

| N | SushiSYCL | One recording | DPC++ | One recording |
| ---: | ---: | ---: | ---: | ---: |
| 1 | 13.59 (13.43–13.97) | 14 us | 17.59 (17.52–18.73) | 18 us |
| 4 | 6.21 (6.05–6.38) | 25 us | 9.44 (9.37–9.60) | 38 us |
| 16 | 2.87 (2.85–2.89) | 46 us | 5.74 (5.71–5.80) | 92 us |
| 64 | 2.01 (2.00–2.03) | 129 us | 5.70 (5.67–5.71) | 365 us |
| 256 | 1.80 (1.79–1.81) | 460 us | 8.34 (8.33–8.35) | 2.1 ms |
| 1024 | 1.82 (1.81–1.84) | 1.9 ms | 20.35 (20.26–20.40) | 20.8 ms |

With SushiSYCL a node costs 1.80 to 2.01 us from 64 nodes on. With DPC++ it costs least at 64 nodes,
5.70 us, and 20.35 at 1024. A recording has paid for itself once the replay has saved its cost
against the chain layer. By the W1 rows of the next table that takes one step at 16, 256 and 1024
nodes with SushiSYCL, and 2, 2 and 4 with DPC++.

## The SYCL library under the runtime

SushiRuntime builds with several SYCL toolchains, and the contenders use none. This table holds the
rows of two builds of the same commit, one with SushiSYCL and one with DPC++ (libsycl 8.0.0 compiler
20251229), in `run(steps)`; W4 is in `run(1)`:

| Workload | Replay, SushiSYCL | Replay, DPC++ | Chain, SushiSYCL | Chain, DPC++ |
| --- | ---: | ---: | ---: | ---: |
| W1, N = 1 | 1.22 (1.20–1.39) | 1.19 (1.17–1.20) | 4.86 (4.80–5.26) | 6.25 (6.02–7.67) |
| W1, N = 16 | 1.13 (1.12–1.14) | 1.09 (1.08–1.09) | 4.98 (4.68–5.02) | 6.28 (6.19–6.36) |
| W1, N = 256 | 1.02 (1.01–1.02) | 0.98 (0.98–0.98) | 4.74 (4.68–4.97) | 6.21 (6.07–6.30) |
| W1, N = 1024 | 1.02 (1.02–1.03) | 0.98 (0.98–0.99) | 4.77 (4.73–5.03) | 6.19 (6.17–6.35) |
| W2, W = 16 | 9.3 (9.1–9.3) | 9.0 (8.9–9.2) | 84.9 (83.1–88.3) | 103.9 (100.2–109.9) |
| W2, W = 64 | 16.9 (16.8–17.6) | 16.5 (16.4–16.6) | 324.9 (311.9–327.4) | 406.9 (404.0–412.1) |
| W2, W = 256 | 47.9 (47.8–47.9) | 47.2 (47.2–47.2) | 1220.4 (1210.5–1297.3) | 1593.9 (1574.2–1616.4) |
| W3, 8 × 8 | 22.4 (22.3–22.6) | 22.0 (22.0–22.1) | 323.2 (320.6–327.0) | 437.1 (419.2–476.5) |
| W3, 16 × 16 | 57.5 (57.3–57.6) | 56.1 (56.0–56.1) | 1222.8 (1210.5–1288.8) | 1786.8 (1779.5–1818.5) |
| W4, reuse, N = 16 | 1.77 (1.75–1.81) | 1.75 (1.74–1.75) | 5.56 (5.54–5.65) | 6.69 (6.58–6.79) |
| W4, reuse, N = 256 | 1.30 (1.29–1.30) | 1.26 (1.26–1.26) | 5.21 (4.91–5.23) | 6.55 (6.40–6.65) |
| W4, update, N = 16 | 2.66 (2.64–2.73) | 4.54 (4.50–4.60) | 5.61 (5.57–5.63) | 6.67 (6.60–6.88) |
| W4, update, N = 256 | 1.94 (1.94–1.95) | 3.92 (3.90–3.94) | 5.27 (5.20–6.08) | 6.49 (6.37–6.57) |
| W4, rebuild, N = 16 | 5.95 (5.92–6.09) | 9.61 (9.47–9.64) | 5.81 (5.74–5.85) | 7.17 (7.15–7.39) |
| W4, rebuild, N = 256 | 3.92 (3.90–3.98) | 11.18 (10.68–11.29) | 5.76 (5.64–5.95) | 7.55 (7.42–7.58) |
| W5, 2^20 floats | 231.9 (231.0–236.4) | 236.1 (235.9–238.6) | 261.1 (260.0–264.6) | 266.3 (264.8–267.1) |

A replayed step takes about as long on both. DPC++ runs it in 0.96 to 0.99 times SushiSYCL's time on
W1 to W3 and under `reuse`, and in 1.02 times on W5, so what a replay gains over the contenders
comes from what the runtime recorded and not from the SYCL library.

The library counts where the host has work at every step. On the chain layer, which submits each
kernel through it, DPC++ takes 1.19 to 1.46 times as long on W1 to W4. A replay's `update` takes
1.71 to 2.02 times as long and its `rebuild` 1.61 to 2.85. With DPC++ an `update` is therefore
slower than a rebuild on Taskflow or Kokkos Graph, 1.12 to 1.54 times.

## Where SushiRuntime stands

Each cell divides the median of SushiRuntime's replay by the contender's and gives the range over
the sizes and both call shapes; below 1 SushiRuntime is faster. Taskflow and Kokkos have no
whole-graph update, so the first two W4 rows divide by their rebuild. The row of handed values comes
from the later session.

| Workload | Against raw CUDA Graph | Against Taskflow | Against Kokkos Graph |
| --- | ---: | ---: | ---: |
| W1, N = 1, `run(steps)` | 0.27 | 0.28 | 0.26 |
| W1, N = 1, `run(1)` | 0.94 | 0.94 | 0.92 |
| W1, N = 16 to 1024 | 1.00 to 1.02 | 1.00 to 1.02 | 0.90 to 0.95 |
| W2 | 0.05 to 0.21 | 0.05 to 0.21 | 0.05 to 0.21 |
| W3 | 1.01 to 1.04 | 1.01 to 1.04 | 0.89 to 0.96 |
| W4, nothing changed | 0.97 to 1.01 | 0.51 to 0.57 | 0.38 to 0.44 |
| W4, captures changed | 1.36 to 1.39 | 0.76 to 0.86 | 0.57 to 0.66 |
| W4, values handed over | 1.01 to 1.03 | 1.01 to 1.02 | 0.91 to 0.95 |
| W4, rebuilt | 1.56 to 1.94 | 1.54 to 1.92 | 1.15 to 1.47 |
| W5 | 1.00 | 0.99 to 1.00 | 1.00 |

The scheduler, layer 0, is slower than SushiRuntime's own chain layer on every row, 1.20 to 3.7 times.
[REPLAY_COST_MODEL.md](../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md#windows) says why its idle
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
