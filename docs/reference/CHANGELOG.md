# Changelog

## Unreleased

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

## v0.8.0 — 2026-12-09

- 2026-12-09 — scheduler: Let one poller take a split node's submitted parts, so two pollers of one node no longer race on them (B-65, `event_polling.cpp`).
- 2026-12-09 — memory: Gave no USM kind when a CPU device under AdaptiveCpp answers host USM, since that backend names shared USM so too (B-193, `sycl_usm_source.cpp`).
- 2026-12-08 — deps: Pinned SushiLog v0.5.3, which adds `shut_down_logging()` (`cli/sushistack.deps.toml`).
- 2026-12-07 — api: Added `AdvancedControls::device_of`, the device whose plain, in-order or profiling queue a task body was given (`advanced_controls.hpp`).
- 2026-12-07 — machine: Replaced the slice, regions and combine callables of `NodeSplit` with data: range maps per operand, an operation, parameter words, a grain, a cost and a join (B-65, `node_split.hpp`, `RangeMap`).
- 2026-12-07 — machine: Added `BoundedBandMap`, a band whose last part stops at the operand's end, and `K_MAX_SPLIT_PARAMETERS`, 32 words, the cap of a split's parameters (B-65, `bounded_band_map.hpp`).
- 2026-12-07 — api: Added `Runtime::set_work_sharing` with Off, Time or Energy; with it off every node runs whole (B-65, `core/work_sharing.hpp`).
- 2026-12-07 — partitioning: Sized a split's parts so every executor finishes at one modelled time from speed by size, and judged a cut through `SplitObjective`, by time or by energy (B-65, `split_objective.hpp`).
- 2026-12-07 — coherence: Inserted a fold node after the parts of a `Fold` split, on the join device, after the copies of the other parts' partials (B-65, `fold_node.hpp`).
- 2026-12-07 — task: Ran each part through `PartRunner`, local by `QueuePartRunner` and routed by `RoutedPartRunner`; a mixed node completes when its last share arrives (B-65, `part_runner.hpp`).
- 2026-12-07 — offload_coordination: Added `WorkerPartRunner`, which runs a part on a worker's device; a part the worker refuses or a lost worker holds reruns locally (B-65, `worker_part_runner.hpp`).
- 2026-12-07 — wire: Changed protocol version 6: TASK_DISPATCH carries a part's range and the byte runs it writes, and HELLO carries each device's key and static profile (B-65, `wire_messages.hpp`).
- 2026-12-07 — buffer_exchange: Landed each output through an `OutputLanding` registered per task; a remote part writes only its declared runs into the join device's instance (B-65, `output_landing.hpp`).
- 2026-12-07 — device_profile: Changed the profile file to format version 3 with an optional `power_watts` per device (B-65, `device_profile_file.cpp`).
- 2026-12-07 — execution: Fed the measured time of each part back to the profile store, and took the store in place of the runtime context (B-65, `partition_measure.cpp`).
- 2026-12-07 — dependency_tracking: Fixed a cycle when two threads recorded nodes that cross on two buffers; every node takes one position in a total order before its accesses resolve (B-65, `dependency_tracker.hpp`).
- 2026-12-07 — dependency_tracking: Kept each buffer's history as an interval index of writes and reads, so recording N disjoint tiles of a buffer costs O(log N) per access (B-65, `access_index.hpp`).
- 2026-12-07 — partition_session: Partitioned a graph whose buffers all have a device when a node declares a split; before, such a graph ran whole (B-65, `graph_partition_problem.hpp`).
- 2026-12-07 — tools: Resolved a quoted include under the test tree in the device source check, as the build does (`check_device_sources.py`).
- 2026-12-07 — partitioning: Cut a split node fixed only by the home of its buffers; a node the consumer placed is still never cut (B-65, `partition_problem.hpp`).
- 2026-12-07 — task: Joined the parts of a node with a barrier, which holds no host thread, when every part ran in the join queue's context (B-65, `queue_part_runner.cpp`).
- 2026-12-07 — dependency_tracking: Exported `AccessIndex` from the library (`access_index.hpp`).
- 2026-12-07 — record_blocks: Added `RecordBlocks`, which hands out the recording entries from blocks a graph rewinds instead of freeing (B-65, `record_blocks.hpp`).
- 2026-12-07 — graph: Added `TaskGraph::restart()`, which a plan cache calls in place of building a new graph, and skipped the cycle check of a graph of roots (B-65, `task_graph.hpp`).
- 2026-12-07 — graph: Added `benchmark_plan_cycle`, which times the rerun, rebuild and tiles cycles of 1, 16 and 256 nodes (B-65, `tests/surface/api/graph/benchmark_plan_cycle.cpp`).
- 2026-12-07 — test_runner: Called `SushiLog::shut_down_logging()` last in the test main (`test_main.cpp`).
- 2026-12-06 — api: Moved `DeviceIndex` out of `buffer_storage.hpp` into `device_index.hpp`, which `sushiruntime.hpp` lists (`device_index.hpp`).
- 2026-12-06 — api: Added `sushiruntime_testing.hpp`, the umbrella for a consumer's test stand-ins (`recording_allocation_owner.hpp`).
- 2026-12-06 — api: Enforced the umbrella-header rule: 105 tests include the headers that declare their names, `sushiruntime.hpp` lists 46 headers, and `compile_sushiruntime.cpp` checks it (`tools/settings.py`).
- 2026-12-06 — cli: Made sr build clean a tree whose packages moved to other digests before it compiles, so no object keeps old headers; needs sushicore 0.22.0 (`cli/sushiruntime/services/library_packages.py`).
- 2026-12-05 — api: Added `NodeOptions::orders_after_dependencies`, off by default; the scheduler launches a task that set it while its last predecessor still runs, handed that predecessor's event (B-213, `submit_release.hpp`).
- 2026-12-02 — build: Asked the installed sushicore package for its cmake folder when the configure did not pass it, so a configure from a preset finds the test support module without the CLI (`cmake/SushiRuntimeTests.cmake`).
- 2026-12-02 — repository_hygiene: Added `.clang-format` and `.editorconfig` (B-54).
- 2026-12-01 — cli: Required SushiCore 0.21.1 and Python 3.11, and dropped `tomli`; the tooling version in `tools/settings.py` matches the pin (`pyproject.toml`).
- 2026-12-01 — backlog: Moved every RW and KI entry to one table of B-<n> IDs; `docs/backlog/ID_MAP.md` maps each old ID.
- 2026-12-01 — tests: Took `tolerance.hpp` from the SushiCore package through `sushi_test_support()` and removed the two copies (`SushiRuntimeTests.cmake`).
- 2026-12-01 — build: Moved the option guards of the root `CMakeLists.txt` into `sushiruntime_add_examples()`, `sushiruntime_add_install_rules()` and `sushiruntime_add_test_tree()` (`cmake/`).
- 2026-11-25 — general: Fault a host dereference of Device memory on the host backend (RW-175).
- 2026-11-25 — api: Added RuntimeConfig::guard_device_memory and HostRuntimeConfig::guard_device_memory, off by default; Runtime::create() refuses it over a non-CPU device (RW-175, `runtime_config.hpp`).
- 2026-11-25 — scheduler: Released a kernel whose last outstanding predecessor was just submitted on the same device at that submit, to wait for it on the device (RW-176, `submit_release.hpp`).
