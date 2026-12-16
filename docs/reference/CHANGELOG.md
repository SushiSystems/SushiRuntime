# Changelog

## Unreleased

- 2026-12-16 — cmake: Made the package config find SushiProfiler, so find_package(SushiRuntime) works on a package built with the profiler (B-250).
- 2026-12-16 — docs: Corrected the manual against the code: the replay lanes, the chain's refusals, 21 profiler zones, the public modules and targets, the placement refusals and a worker's batch order (`docs/`).
- 2026-12-16 — cli: Named the shard names that the filter of sr test matches in its help (`cli.py`).
- 2026-12-16 — benchmarks: Reran the comparison with contenders after the lane race, 182 rows and a second run; W3 replays in 22.6 and 56.1 us a step against raw CUDA Graph's 23.7 and 57.4 (`results/rtx_3080_ti_windows.csv`).
- 2026-12-16 — design: Added GRAPH_REPLAY phase 20, verified phases 17 and 20 on the comparison's `run(steps)` rows, and named the host cost of a replayed `run(1)` step (B-239, `LANE_RACE.md`, `REPLAY_COST_MODEL.md`).
- 2026-12-16 — observability: Added `ProfilingLedger::read()`, which appends a run's records and leaves the next run's row sizes alone; the lane planner reads its node costs with it (`profiling_ledger.hpp`).
- 2026-12-16 — execution: Raced a wide replayed plan's costed, every-edge and one-lane recordings on its first steps and kept the fastest; W3 at 16 × 16 went from 99.2 to 56.1 us a step (B-240, `raced_steps.hpp`).
- 2026-12-16 — benchmarks: Reran the comparison with contenders, 182 rows and a second run for the spread; W3 at 16 × 16 replays in 99.2 us against raw CUDA Graph's 57.8 (`results/rtx_3080_ti_windows.csv`).
- 2026-12-16 — design: Verified GRAPH_REPLAY phases 9 and 19 and marked phase 17 built, its 5% on W3 not met (B-240, `GRAPH_REPLAY/README.md`, `REPLAY_COST_MODEL.md`).
- 2026-12-16 — design: Measured parking idle scheduler workers against the 100 us sleep: the park lost on 22 of 24 layer-0 rows, a median of 1.73 times, and the sleep stays (B-226, `REPLAY_COST_MODEL.md`).
- 2026-12-16 — profiling: Added `Benchmark_ReplayedRebuild`, which splits a replayed rebuild into zones; the finalize takes 6.57 of 11.45 us per node (B-230, `benchmark_replayed_rebuild.cpp`).
- 2026-12-16 — execution: Kept a reused plan's recording when its captures are unchanged and updated it when only they changed; W4 reused went from 10.59 to 1.27 us per node (`recorded_captures.cpp`).
- 2026-12-16 — execution: Recorded a replayed plan node by node on the lanes a costed planner picks from a per-device probe; W3 at 16 × 16 went from 321.0 to 99.2 us a step (`costed_lane_planner.hpp`).
- 2026-12-16 — api: Added `RuntimeConfig::replay_lanes`, which records a replayed plan on one lane, on every edge or on costed lanes (`runtime_config.hpp`).
- 2026-12-16 — api: Picked replay launches from a run's fixed step count and submitted a step or a launch through one `ChainReplay::submit(steps)` (B-233, `layer_steps.cpp`).
- 2026-12-15 — benchmarks: Reran the comparison with contenders, 182 rows and a second run for the spread; a one-node replayed step takes 1.19 us against raw CUDA Graph's 5.02, and phase 15 is verified (`BENCHMARKS.md`, B-228).
- 2026-12-15 — design: Recorded GRAPH_REPLAY ruling 10, no native CUDA path, and withdrew phase 16, whose 0.5 us target needs one (`GRAPH_REPLAY/README.md`, `REPLAY_COST_MODEL.md`).
- 2026-12-15 — benchmarks: Moved `build_type` and `sycl_runtime` from the CSV header into each row, format 3, so a file several programs append to names each row's program (`csv_report.cpp`).
- 2026-12-15 — benchmarks: Replaced the switches over `Workload` with one table of workload facts and one runner table per catalog, so a new workload is one more row (`workload.cpp`, `workload_table.hpp`).
- 2026-12-15 — api: Split `step_run.cpp`: `layer_choice.cpp` picks a run's layer, `layer_steps.cpp` drives its steps and `batch_steps.cpp` holds a batch's step prelude (`step_layers.md`).
- 2026-12-15 — graph: Grouped a plan's replay recordings, its launch and their refusals in `ReplayRecordings`, which `ChainPlan` holds once (`replay_recordings.hpp`).
- 2026-12-15 — execution: Replaced `ExecutionEngine::is_cancelled()` with the pure `cancel_signal()`, a `CancelSignal` a step loop takes once per run and reads with one atomic load (`cancel_signal.hpp`).
- 2026-12-15 — runtime: Replayed up to 16 nodes of a fixed-count run's steps per launch; W1's one-node replayed step went from 5.26 to 1.19 us (`launch_budget.hpp`, `step_run.cpp`, B-231).
- 2026-12-15 — benchmarks: Added the build type, SYCL runtime and driver model to the comparison's CSV header, and W4's `record` variant, a recording's cost per node (`graph_runtimes/`, B-229).
- 2026-12-15 — design: Recorded where a replayed step's 0.6 us above raw CUDA Graph goes, 0.5 us in SYCL's graph submit, and verified GRAPH_REPLAY phase 18 (`REPLAY_COST_MODEL.md`).
- 2026-12-15 — benchmarks: Replaced the comparison tables with the 180 rows of `results/rtx_3080_ti_windows.csv`: replay leads W1 from N = 16 and W2, trails W3 and W4; the old W4 lead did not reproduce (`BENCHMARKS.md`).
- 2026-12-15 — execution: Changed a replayed step to submit without an event unless a window reads host words, and moved that wait into the recording (`chain_replay.cpp`).
- 2026-12-15 — benchmarks: Added the graph runtime comparison, `sr bench graph_runtimes [--contenders]`: five workloads on three layers beside raw CUDA, Taskflow and Kokkos, one process per row (`applications/benchmarks/graph_runtimes/`).
- 2026-12-15 — design: Recorded the owner's rulings 5 to 9 on replay cost, the comparison's contenders kept in the repository (B-227).
- 2026-12-15 — design: Added GRAPH_REPLAY phases 15 to 19, a cost model of replay fitted to the Windows comparison table, and marked that table's rows as never run on layer 2 (`REPLAY_COST_MODEL.md`, `BENCHMARKS.md`).
- 2026-12-15 — dependencies: Moved the exact sushicore 0.25.4 pin to `.github/constraints.txt`, read through `PIP_CONSTRAINT`; `cli/pyproject.toml` keeps the lower bound the pin checker requires.

## v0.8.1 — 2026-12-15

- 2026-12-15 — tooling: Required sushicore 0.25.4, whose unlinked checker leaves Unity projects out (`cli/pyproject.toml`, `tools/settings.py`).
- 2026-12-15 — tooling: Required sushicore 0.25.3, which reads binary Unity references and FindAssets type filters (`cli/pyproject.toml`, `tools/settings.py`).
- 2026-12-15 — design: Marked PLAN_BUILD_COST phase 7, the single-device fast path, and GRAPH_REPLAY phase 14, the host-only event guard, built.
- 2026-12-15 — tooling: Dropped the _ENV_OVERRIDES known finding, which sushicore 0.25.2 no longer reports (B-225).
- 2026-12-15 — tooling: Required sushicore 0.25.2, whose unlinked checker keeps each stack's rules in its adapters (`cli/pyproject.toml`, `tools/settings.py`).
- 2026-12-14 — tooling: Required sushicore 0.25.1, whose unlinked checker no longer reports vendored, harness, route and excused files (`cli/pyproject.toml`, `tools/settings.py`).
- 2026-12-14 — api: Added `RunBatch`, which starts several graphs in list order as one pending run and returns a `BatchRunHandle` with one wait (`run_batch.hpp`).
- 2026-12-14 — execution: Added `submit_sequence`, which runs a list of plans as one pending run on the host and scheduler engines (`execution_engine.hpp`).
- 2026-12-14 — execution: Fixed a profiled chain logging UnreadableEvent for a host-only task; the task now records a host span (`chain_run.cpp`).
- 2026-12-14 — graph: Made a graph whose nodes all sit on one device skip placement and coherence planning (`single_device_check.hpp`).
- 2026-12-14 — api: Made a plan reuse keep its chain classification and registrations when no offload coordinator is installed (`plan_cache.cpp`).
- 2026-12-14 — scheduler: Added `set_drain_call`, which the scheduler calls when the last task of a run retires (`task_scheduler.hpp`).
- 2026-12-14 — handle: Made a `std::byte`, `unsigned char` or `char` view read any buffer as its bytes at any offset (`bound_operands.hpp`).
- 2026-12-14 — cli: Stopped cleaning the build tree when a package digest changes; sushicore's package mirror keeps unchanged files' times (`library_packages.py`).
- 2026-12-14 — tooling: Required sushicore 0.25.0, whose unlinked checker now runs in `check` (`cli/pyproject.toml`, `tools/settings.py`).
- 2026-12-10 — tooling: Required sushicore 0.24.0, which removes the pre-commit hook (`cli/pyproject.toml`, `tools/settings.py`).
- 2026-12-10 — ci: Removed the job that built SushiBLAS against each commit (`.github/workflows/ci.yml`).
- 2026-12-10 — tools: Removed the pre-commit hook; the checkers run through `python -m sushicore.tools check .` and CI, and the commit-msg hook stays (`tools/hooks/`).
- 2026-12-10 — docs: Rewrote the retired phase codes (BB-n, WP-n, H9, P3, R9) in READMEs, test comments and backlog rows to the integer phases of their design topics (`docs/design/README.md`).
- 2026-12-10 — tooling: Dropped the `Backlog:` commit line, set the tooling minimum to sushicore 0.23.0 and gave the six design topics six sections (`tools/settings.py`).
