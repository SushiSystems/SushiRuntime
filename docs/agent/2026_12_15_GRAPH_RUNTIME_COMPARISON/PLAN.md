# Graph runtime comparison: plan

**Status:** Shipped — 2026-12-15. Jobs 1 to 5, 9 and 10 done; job 6 built, its gain inside the spread; job 7 withdrawn by measurement; job 8 withdrawn by GRAPH_REPLAY ruling 10, no native CUDA path. The table was rerun with contenders after the SOLID fixes, 182 rows verified, and B-228 closed.
**Implements:** GRAPH_REPLAY phase 15, GRAPH_REPLAY phase 16
**Designs:** LAYERED_EXECUTION

The owner asked for SushiRuntime to be faster on Windows than Kokkos and Taskflow, and for the
comparison to live in the repository so its rows can be shared and rerun. The rulings are
GRAPH_REPLAY's 5 to 9; the cost model and the phases are in
[`REPLAY_COST_MODEL.md`](../../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md). The work runs inline, in
one session, in the order of the table.

## Jobs

| Job | Work | Acceptance criterion | State |
| --- | --- | --- | --- |
| 1 | `applications/benchmarks/graph_runtimes/harness/`: options, workloads and oracles, the timing driver, statistics, the CSV report, machine facts | Every program of the comparison times, checks and writes its rows through `run_benchmark()` | Built |
| 2 | `sushiruntime/`: `sr_graph_runtimes`, one runner per workload over `GraphSession` | `sr bench graph_runtimes` prints every row with `verified=yes` on the RTX 3080 Ti | Measured |
| 3 | `contenders/`: raw CUDA, Taskflow and Kokkos programs over one builder per workload | `sr bench graph_runtimes --contenders` builds `build/contenders-release` and prints every contender row with `verified=yes` | Done: 108 contender rows verified, one process each |
| 4 | `sr bench <scenario> [--contenders]`, the `cuda_root`, `kokkos_root` and `taskflow_root` settings, `cli/tests/test_graph_runtimes_bench.py` | The tests of `test_graph_runtimes_bench.py` pass | Done: 12 pass |
| 5 | The two READMEs, `NOTICE.md`, `CLI_GUIDE.md`, `cli/README.md` | `python -m sushicore.tools check .` is clean | Written |
| 6 | Phase 16, item 1: `RecordedSteps::submit()`; a recording without a late-bound window submits through `execute_graph()` with no event | The chain-replay tests pass, and W1 at N = 1 on replay falls from the baseline | Built: tests pass; 5.57 to 5.10 us, five runs each whose ranges overlap, so no gain is claimed |
| 7 | Phase 16, item 2: `arm_step()` per layer in `step_run.cpp`; the chain and replay layers skip the rearm | The step-run, chain-run, chain-replay and host-step-run tests pass | Withdrawn: no row moved over five runs; reverted |
| 8 | Phase 16, item 3: the cost a replayed step pays above raw CUDA Graph's launch, split by zones into the step loop, SYCL's `execute_graph` and the adapter's launch, and cut where it serves nothing for an untimed run | W1 at N = 1 on replay, `run(steps)`, within 0.5 us of raw CUDA Graph's one-node step from the same comparison | Withdrawn: measured, and out of reach under ruling 10 |
| 9 | `docs/reference/BENCHMARKS.md` regenerated from the CSV, with spread, the layer that ran and the machine | Every SushiRuntime and contender row of the CSV is on the page | Done: 180 rows, 180 cells |
| 10 | One process per row: `--list-rows`, `--variant`, the `sleep_100us_median_us` column, and the CLI running each listed row alone | A full run's GPU-bound rows equal the same rows run alone | Done: W5 on replay 238.7 us in the full run against 240.3 alone; W3 at 16 x 16 291.2 against 291.2 |

## Findings

- **The first baseline measured the machine.** Rows that shared one process ran on whatever
  P-state the row before left. After about 1.5 s at 13 to 15% load, as on the scheduler's
  wavefront rows, the RTX 3080 Ti drops from P2 (1665 MHz, 9251 MHz memory) to P3 (780 MHz,
  5001 MHz) and holds it through the next rows, which ran 1.82 times slower. A clock trace taken
  with `nvidia-smi` every 100 ms showed the drop. Job 10 runs each row in a new process, whose new
  context starts in P2.
- **The first baseline's halving was not phase 16.** Run again in one session, the build without
  phase 16 gave the numbers the build with it gave: chain 5.8 us per node, replay 1.0 us per node
  from N = 16.
- **A finer idle pause slows the scheduler.** A high-resolution waitable timer lasted 513 us for a
  100 us pause on Windows 10 build 19044, against 15.9 ms for `sleep_for` at the default tick.
  Every layer-0 row ran 1.3 to 2.6 times slower with it. B-226 now asks whether parking idle
  workers beats the sleep.
- **What is left of phase 16.** A one-node replayed step costs 5.23 us in `run(steps)`, 0.62 us
  above raw CUDA Graph's 4.61. In `run(1)` every runtime pays a synchronize round trip of 3.8 to
  5.9 us, so the 10.8 us measured there is no gap of SushiRuntime's own: raw CUDA Graph takes 10.0
  to 10.6 us for the same step. Job 8 was aimed at the run's fixed cost and now aims at the step.
- **Job 8: SYCL's graph submit holds the gap.** A trace of the adapter through `sr bench` shows one
  `urEnqueueCommandBufferExp` per replayed step and no other adapter call. VTune's user-mode
  sampling, attached to the W1 replay row at N = 1, puts 4.2 us of the step in `cuGraphLaunch`, as
  in raw CUDA Graph's row, about 0.5 us in SYCL's handler-based submit inside `execute_graph`, and
  about 0.1 us in SushiRuntime's step loop. Both rows wait on the device 16 to 17% of the time. The
  toolchain has no graph submit without a handler, so the 0.5 us goes only with a native CUDA path,
  which GRAPH_REPLAY ruling 10 rules out; phase 18 pays it once per launch
  instead ([REPLAY_COST_MODEL.md](../../design/GRAPH_REPLAY/REPLAY_COST_MODEL.md), phase 18). Later in the session every row
  had moved: raw CUDA Graph's one-node step took 5.30 us under the profiler against 4.61 in the
  comparison, and SushiRuntime's replayed step 5.22 us without it, so a gap of 0.1 us cannot be
  read from medians of 15 samples taken at different times.
- **The earlier W4 lead did not reproduce.** The table `BENCHMARKS.md` carried before, from a harness
  outside the repository, put SushiRuntime's cached rebuild ahead of the three graph runtimes on W4. The
  in-tree harness measures it 1.7 to 2.3 times slower than Taskflow and Kokkos Graph; B-230 splits
  the replay layer's cost there.
- **One outlier.** Taskflow's `run(1)` row at N = 1 had quartiles of 7.61 and 562.92 us in the full
  run. Three reruns gave medians of 10.46 to 10.49 us with upper quartiles at or under 10.72, so
  `BENCHMARKS.md` carries the row as measured.
