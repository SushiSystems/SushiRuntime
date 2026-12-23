# Changelog

## Unreleased

- 2026-12-23 — cli: Raised sushicore to 0.27.1 with the other repositories of the stack (`cli/pyproject.toml`).
- 2026-12-23 — cli: Raised sushicore to 0.27.0 with the other repositories of the stack (`cli/pyproject.toml`).
- 2026-12-23 — transfer: Fixed an access violation in copies between devices of two SYCL contexts, such as a CPU and a GPU (B-222, B-238, `host_staged_path.cpp`, `submit_host_join()`).
- 2026-12-23 — memory: Added the `HostAccess` port and its USM adapter, which copies shared and device memory on the device that owns it (`host_access.hpp`, `usm_host_access.hpp`).
- 2026-12-23 — scheduler: Ended the pause of an idle worker when a task comes back from another machine; on Windows the pause lasted up to 15.6 ms (`idle_pause.hpp`, `TaskScheduler::submit()`).
- 2026-12-23 — scheduler: Fixed a `RunBatch` on a cluster, which began its next step or returned while a node of the step was out at a worker (`quiescence_latch.hpp`, `TaskScheduler::close_run()`).
- 2026-12-23 — execution: Fixed a `RunBatch` started right after another run, which could run its plans out of list order (`scheduler_execution_engine.cpp`, `host_execution_engine.cpp`).
- 2026-12-23 — core: Added `steady_time()`, a `Clock` reading as a point of the steady clock (`clock.hpp`).
- 2026-12-23 — partition_session: Stopped cutting a node that a placement rule matched, and a late-bound node, whose window a part ignored (`graph_partition_problem.cpp`).
- 2026-12-23 — task: Placed a node on the device its anchor buffer was made on; the lowest device with a copy moved it after its first run (`handle_location.hpp`).
- 2026-12-23 — scheduler: Cleared the dispatch attempts of a node that an aborting run skips (`offload_gate.hpp`).
- 2026-12-23 — cli: Raised sushicore to 0.26.0 with the other repositories of the stack (`cli/pyproject.toml`).
- 2026-12-22 — cli: Listed `backlog`, `design` and `map` under a Records panel on the help screen (`cli/sushiruntime/cli.py`).
- 2026-12-22 — execution: Let a replay record a device-sized launch and a late-count resolver no host provider feeds, so a SushiBLAS reduce, scan or counting sort no longer keeps its graph on the chain (`chain_replay.cpp`).
- 2026-12-22 — api: Added `Recorder::raw_kernel(access, handles, body)`, a command group over bound operands that a replay takes, and `dispatch_device()`, the device a command group runs on (`docs/design/GRAPH_REPLAY/README.md`).
- 2026-12-17 — cmake: Adopted `SushiBuild` on CMake 3.29, gated header checks, bounded SYCL link jobs, enabled reused PCH and unity tests, and made GPU locator includes explicit; not built yet (`docs/design/BUILD_THROUGHPUT/README.md`).
- 2026-12-17 — cli: Moved distributed builds to a build tree of their own, selected with the same flag in every command that reads a tree (`cli/`).
- 2026-12-17 — cli: Raised sushicore to 0.25.8 with the other repositories of the stack (`cli/pyproject.toml`).
- 2026-12-17 — cli: Raised sushicore to 0.25.7, the first release that carries `sr map` (`cli/pyproject.toml`).
- 2026-12-17 — cli: Added `sr map`, which opens a zoomable map of the repository's modules and answers who depends on whom (`cli/`).

## v0.9.0 — 2026-12-16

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
