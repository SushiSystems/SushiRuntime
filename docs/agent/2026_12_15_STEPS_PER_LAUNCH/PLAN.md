# Several steps per launch: plan

**Status:** Open — every job met its criterion on 2026-12-15, B-229 and B-231 closed; not yet committed.
**Implements:** GRAPH_REPLAY phase 18
**Designs:** LAYERED_EXECUTION, PLAN_BUILD_COST

The owner chose phase 18 as the next phase on 2026-12-15, run inline, and kept the native CUDA
replay path set aside. Profiling put the 0.6 us a replayed one-node step pays above raw CUDA Graph
in SYCL's handler-based graph submit (0.5 us) and SushiRuntime's step loop (0.1 us); the
comparison plan's job 8 holds the split. Phase 18 spends one launch on k steps, so a count-driven
run pays the launch, and that submit with it, once per k steps.

## Jobs

| Job | Work | Acceptance criterion | State |
| --- | --- | --- | --- |
| 1 | B-229: the result file's header names `build_type`, `sycl_runtime` and `driver_model`; W4's `record` variant, timed by its runner, gives a recording's record-and-finalize time per node | A new CSV's header holds the three keys, and `--variant record` rows run at N = 1, 4, 16, 64, 256 and 1024 with `verified=yes` | Done |
| 2 | `RecordedSteps::steps()`; `RecordedChain` records its order k times; `ChainPlan::unrolled` and `ChainPlan::drop_recordings()`, which the plan cache and the region composer call | The graph and execution tests of the recording pass | Done |
| 3 | `launch_steps()`, the node budget, `prepare_launch_steps()` and `ChainReplay::submit_launch()` | Small tests show a one-node plan takes the budget in steps, a plan over half the budget one, a late window one | Done |
| 4 | `run_launches()` in `step_run.cpp`: a count-driven replay launches k steps at a time and the remainder one at a time | A one-kernel graph leaves the chain's bytes over a budget and three steps, and a graph with a hook keeps them too | Done |
| 5 | GRAPH_REPLAY phase 18, `REPLAY_COST_MODEL.md`, `chain_replay.md`, LAYERED_EXECUTION, the harness README, the changelog | `python -m sushicore.tools check .` is clean | Done |
| 6 | One release build, the tests of the changed modules, W1 on replay at N = 1, 4 and 16, five runs each, and the record series | W1 at N = 1 at most 1.5 us per step with bytes equal to layer 1, N = 16 inside its baseline range | Done |

## Baseline

W1 on replay, `run(steps)`, us per node, five runs of 15 samples each on the release build before
the change:

| N | Medians | Median of medians |
| ---: | --- | ---: |
| 1 | 5.435, 5.256, 5.391, 4.981, 5.145 | 5.256 |
| 4 | 1.886, 1.856, 2.063, 2.083, 1.762 | 1.886 |
| 16 | 1.098, 0.961, 1.216, 1.242, 1.285 | 1.216 |

## Results

One release build, first time clean. The tests of the four changed modules ran on it with
`sr test --type release --module <m>`: graph 2 of 2 shards, execution 12 of 12, graph_runtimes 3
of 3 (59 cases), api 816 cases with no failure; every one of the 13 `Medium_Replay` cases ran on
CUDA and none skipped. `sr run --type release sr_engine_tests` with a filter ran the five
`Small_LaunchBudget` cases and the two `Small_RecordedSteps` cases, all passed.

W1 on replay after the change, same method as the baseline:

| N | Medians | Median of medians |
| ---: | --- | ---: |
| 1 | 1.189, 1.176, 1.189, 1.196, 1.183 | 1.189 |
| 4 | 1.089, 1.090, 1.090, 1.091, 1.090 | 1.090 |
| 16 | 1.082, 1.077, 1.079, 1.077, 1.079 | 1.079 |

Every row ran on the replay with `verified=yes`. W4's `record` rows, us per node: 14.63 at N = 1,
7.60 at 4, 4.96 at 16, 5.21 at 64, 8.06 at 256, 20.11 at 1024, every one verified, under a header
that names `driver_model: WDDM`, `build_type: Release` and the SYCL runtime.
`results/rtx_3080_ti_windows_steps_per_launch.csv` holds both series.

Passing `--list-rows` through `sr bench` showed that the CLI counted a refused option list as a
failed run, "1 of 0 comparison runs failed", and named a result file it never wrote; it now counts a
refusal apart and names the file only when a row ran, with a test.

## Decisions

- **k = floor(B / N), B = 16.** The cost term `ceil(L / step time)` needs phase 17's probe, which is
  not built. From N = 5 a step's device time exceeds `L`, so the budget's k there moves no row.
- **No join node.** The copies are recorded on one in-order queue, which orders them.
- **`ChainReplay::submit_launch()`.** A replay class of its own would repeat `ChainReplay`'s queue,
  device gate, run mark and drain; the cost-model page's seams say so now.
- **The launch is recorded only for a run of at least k steps**, so a plan run one step at a time
  never records it.
- **The host readies every step of a launch.** States advance and `before_step` runs k times per
  launch, so the host's view after a run is the one a step-by-step run leaves.
