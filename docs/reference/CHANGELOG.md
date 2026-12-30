# Changelog

## Unreleased

- 2026-12-30 — docs: Documented a defect still open: on intel-llvm under Windows two `Runtime` objects that run the same kernel at once, one of them with replay, can compute wrong values (`INTEGRATION.md`).
- 2026-12-30 — cmake: Improved every `std::atomic` in a Windows build with clang++ 23, which called a function for each load and store: sushicore 0.32.3 compiles with `-mcx16` (`pyproject.toml`).
- 2026-12-30 — distributed: Fixed a crash on Windows when a sealed link encrypts or decrypts: the cipher's states could lie where a vector instruction cannot read them (`chacha20.cpp`).
- 2026-12-30 — cmake: Fixed a build on SushiSYCL leaving an NVIDIA GPU out on a machine without the CUDA toolkit, whose `nvcc` SushiSYCL does not run (`DetectGpu.cmake`).
- 2026-12-30 — cli: Changed `sr setup` to install the intel/llvm release v7.2.1 in place of a nightly, and Intel's OpenCL driver only for a toolchain that needs one (`pyproject.toml`).
- 2026-12-30 — ci: Added a job that builds SushiRuntime on SushiSYCL, on Linux and Windows, and runs its tests as often as the workflow's input `repeat` says, once by default (`ci.yml`).
- 2026-12-30 — cli: Added the install of SushiSYCL to `sr setup`, for a checkout on `sr toolchain sushisycl` (`sushistack.deps.toml`).
- 2026-12-30 — topology: Fixed the processor being device 0 on a machine with a GPU under SushiSYCL and AdaptiveCpp: it now comes after every GPU and accelerator, as on intel-llvm (`hw_discovery.cpp`).

## v0.13.0 — 2026-12-29

- 2026-12-29 — docs: Added to the integration guide why a program on Windows can stop while it opens its devices, beside an NVIDIA driver and Intel's OpenCL CPU runtime (`docs/guides/INTEGRATION.md`).
- 2026-12-29 — docs: Added to the replay guide how a kernel gets a value that changes without a changed capture, and the times of W4's variant `handed` (`docs/guides/REPLAY_GUIDE.md`, `docs/reference/BENCHMARKS.md`).
- 2026-12-29 — benchmarks: Added the variant `handed` to W4 of `graph_runtimes`: the graph's first kernel copies the values that change to device memory, so a recorded graph stays as it is (`handed_runner.cpp`, `handed_runner.cuh`).
- 2026-12-29 — topology: Changed the hardware test of `SYCLKernelSupport` to compare two lists of devices, since clang 22 and 23 crash on the loop it had when they compile for an AMD GPU too (`test_sycl_kernel_support.cpp`).
- 2026-12-29 — docs: Added a replay guide and a demo that runs one graph as a chain and as a replay (`docs/guides/REPLAY_GUIDE.md`, `replay_demo.cpp`).
- 2026-12-29 — benchmarks: Measured the comparison again in five rounds, with a replay per layout and with DPC++ beside SushiSYCL (`docs/reference/BENCHMARKS.md`).
- 2026-12-28 — api: Added `NodeOptions::submits_fixed_work`, the promise with which a replay takes a task body and two unordered ones run on the chain (`node_options.hpp`).
- 2026-12-28 — device: Added `DeviceQueueSet::admit()`, so a task body that a replay records finds its device with `device_of()` (`device_queue_set.hpp`).
- 2026-12-28 — api: Added `RuntimeConfig::replay_lane_count`, `replay_race`, `replay_launch_nodes` and `replay_unverified_backends`, which fix one choice of a replay each (`runtime_config.hpp`).
- 2026-12-28 — api: Added `RunReport::replay`, which holds a replayed run's layout, lanes, edges and idle kernels and its predicted and measured step (`replay_statistics.hpp`).
- 2026-12-28 — api: Added batches on layers 1 and 2: a `RunBatch` whose graphs all run as chains on one device, with no hook or provider to call between two steps, goes to one in-order queue (`in_order_batch_run.cpp`).
- 2026-12-28 — api: Fixed a batch entry without counts resolving the counts given to the entry before it (`batch_steps.cpp`).
- 2026-12-28 — api: Fixed `RunReport::cancelled` of a chained or replayed run being true when the cancel came after its last step was submitted (`layer_steps.cpp`).
- 2026-12-28 — api: Fixed a replayed late-bound window past its capacity writing its fault into memory the device cannot reach; the host checks such a window before the step (`step_machinery.cpp`).
- 2026-12-28 — api: Changed the slot of `sized_from_device()`, `based_at_device()` and `LateCount::from_device()` to lie in any memory with an address; only `Residency::Planned` is refused (`dynamic.hpp`).
- 2026-12-28 — report: Added `RunReport::layer_steps`, the steps each layer of a run or a batch ran (`layer_steps.hpp`).
- 2026-12-28 — execution: Added an idle kernel before a replayed plan's roots and one after its sinks where that is cheaper, since each root past the first adds about 4 us to a launch (`replay_price.hpp`).
- 2026-12-28 — execution: Fixed the price of a replayed plan depending on the names of its lanes; it reads the nodes, edges and order that are recorded (`replay_price_ns()`).
- 2026-12-28 — execution: Fixed the replay cost probe charging a join for the launch cost of seven roots; it now prices roots, sinks and edges apart and times its shapes in rounds (`probed_replay_costs.cpp`).
- 2026-12-28 — execution: Fixed the replay cost probe slowing every later launch on CUDA by about 0.5 us; it frees its graphs last to first (`probed_replay_costs.cpp`).
- 2026-12-28 — execution: Changed the lane race to time bursts of submissions in a random order, to compare medians and to drop a slow candidate early (`lane_race.hpp`).
- 2026-12-28 — execution: Fixed a run that failed when a task body threw while a later candidate of the lane race was recorded; the candidate leaves the race (`raced_steps.hpp`).
- 2026-12-28 — execution: Fixed a plan replaying the same recording after a replay of it failed; it runs on the chain until it is compiled or composed again (`chain_replay.cpp`).
- 2026-12-28 — execution: Added a watch over the race's winner, which runs the race again when its speed has moved by more than a quarter (`drift_watch.hpp`).
- 2026-12-28 — execution: Fixed a graph whose captures change before every run recording a replay each time; it runs on the chain after four recordings that did not pay (`replay_payback.hpp`).
- 2026-12-28 — execution: Added the replay of windows whose count or base a kernel of the same step writes; such a plan ran as a chain (`chain_replay.cpp`).
- 2026-12-28 — execution: Changed the late-bound words of a recording to device memory that one copy a step writes, so a replay of several steps no longer waits after each (`window_words.hpp`).
- 2026-12-28 — benchmarks: Added `--layout` and `--launch-nodes` to `graph_runtimes`, which choose how a replay row is recorded (`applications/benchmarks/graph_runtimes/README.md`).
- 2026-12-28 — benchmarks: Changed the result file of `graph_runtimes` to format 4, with nine columns on a row's recording (breaking) (`csv_report.cpp`).
- 2026-12-28 — benchmarks: Changed the default `--warmup` of `graph_runtimes` to 30 runs, which leaves the lane race out of the samples (`run_options.hpp`).
- 2026-12-28 — benchmarks: Added the raw CUDA path `graph_idle_ends`, the same graph between two idle kernels (`contenders/raw_cuda/`).
- 2026-12-28 — benchmarks: Added the W4 variant `update`, a reuse whose kernels captured another value, on SushiRuntime and raw CUDA (`rebuild_variant.hpp`).
