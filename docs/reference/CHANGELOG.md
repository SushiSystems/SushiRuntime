# Changelog

## Unreleased

- 2026-12-29 — docs: Added to the integration guide why a program on Windows can stop while it opens its devices, beside an NVIDIA driver and Intel's OpenCL CPU runtime (`docs/guides/INTEGRATION.md`).
- 2026-12-29 — docs: Added to the replay guide how a kernel gets a value that changes without a changed capture, and the times of W4's variant `handed` (`docs/guides/REPLAY_GUIDE.md`, `docs/reference/BENCHMARKS.md`).
- 2026-12-29 — benchmarks: Added the variant `handed` to W4 of `graph_runtimes`: the graph's first kernel copies the values that change to device memory, so a recorded graph stays as it is (`handed_runner.cpp`, `handed_runner.cuh`).
- 2026-12-29 — topology: Changed the hardware test of `SYCLKernelSupport` to compare two lists of devices, since clang 22 and 23 crash on the loop it had when they compile for an AMD GPU too (`test_sycl_kernel_support.cpp`).
- 2026-12-29 — docs: Added a replay guide and a demo that runs one graph as a chain and as a replay (`docs/guides/REPLAY_GUIDE.md`, `replay_demo.cpp`).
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
- 2026-12-29 — benchmarks: Measured the comparison again in five rounds, with a replay per layout and with DPC++ beside SushiSYCL (`docs/reference/BENCHMARKS.md`).

## v0.12.0 — 2026-12-28

- 2026-12-28 — benchmarks: Measured the comparison with raw CUDA, Taskflow and Kokkos again, on this release built with SushiSYCL (`docs/reference/BENCHMARKS.md`).
- 2026-12-28 — deps: Raised `sushicore` to 0.31.1, which goes on after a build error with `--keep-going` and fetches the processor's OpenCL driver (`cli/pyproject.toml`).
- 2026-12-27 — deps: Added pins for Intel's OpenCL driver of the processor, which `sr setup` fetches from PyPI where none is present (`cli/sushistack.deps.toml`).
- 2026-12-27 — cli: Added `sr build --keep-going`, which goes on after an error with every step that does not need the failed one; it needs `sushicore` 0.31.1.
- 2026-12-27 — api: Added a debug-build `ERROR` naming the caller's line when the host touches a buffer a run in flight writes (`modules/surface/api/include/SushiRuntime/api/data/host_access_guard.hpp`).
- 2026-12-27 — deps: Raised `sushicore` to 0.31.0, which reads both versions of a benchmark's results and leaves slowed rows out of a report (`cli/pyproject.toml`).
- 2026-12-27 — deps: Raised `sushicore` to 0.30.0, whose commands know what a build is for (`cli/pyproject.toml`).
- 2026-12-26 — cli: Added `sr setup --runs-on any-machine`, which installs the CUDA and ROCm toolkits such a build needs, also without a card of theirs (`cli.py`).
- 2026-12-26 — cli: Added `--runs-on any-machine`, which compiles kernels for every GPU in `build/any-machine-<type>`, and `SUSHI_RUNS_ON` and the `runs_on` key (`PortableDevices.cmake`).
- 2026-12-26 — cli: Changed `sr package` to install `build/any-machine-release` (breaking); it installed `build/default-debug` (`packaging.py`).
- 2026-12-26 — cli: Changed `sr build` to compile for the GPUs whose level in `sr devices` is `build` or above, and no longer for every card with a toolkit (`cmake_arguments.py`, `cmake/gpu/`).
- 2026-12-26 — cli: Added `sr devices`, which lists the GPUs and the processor and sets what each is used for by every Sushi program (`cli/sushiruntime/cli.py`).
- 2026-12-26 — cli: Removed `sr setup --no-gpu` (breaking); `SUSHI_DEVICES=cpu` in the environment leaves the GPU toolkits out (`docs/guides/CLI_GUIDE.md`).
- 2026-12-26 — topology: Changed discovery to drop a device the program holds no kernel for, such as a processor's GPU beside the card it was compiled for; `DeviceFilter::require_kernels` keeps it (`hw_discovery.cpp`).
- 2026-12-26 — cmake: Changed a list of NVIDIA cards to one image for the oldest on intel-llvm and oneAPI, which load the first image whatever the card (`cmake/gpu/Cuda.cmake`).
- 2026-12-26 — cmake: Fixed a card the compiler does not know stopping the build of a machine that has others; it is left out with a warning, and one the caller stated still stops it (`GpuBackend.cmake`).
- 2026-12-26 — cmake: Fixed a graphics card added later staying out of a tree that was configured before; each configure finds the cards again and keeps an architecture the caller stated (`GpuBackend.cmake`, `configure_stamp.py`).
- 2026-12-26 — cli: Removed `sr build --rocm` (breaking): a build compiles for the AMD GPUs of the machine on Windows as on Linux, with the toolkit `sr setup` installs (`cli/sushiruntime/`).
- 2026-12-26 — cmake: Added one AMD target per ISA on Windows, where `SR_AMD_ARCH` took a single one, and removed `SR_ROCM_PATH` and `SR_ROCM_DEVICE_LIBS` (`cmake/gpu/Rocm.cmake`).
- 2026-12-26 — cmake: Fixed the GPU of an AMD processor being compiled for beside an AMD card, and on Linux beside an NVIDIA one when the toolkit has no `hipInfo` (`cmake/gpu/AmdAgents.cmake`).
- 2026-12-26 — cli: Fixed a tree keeping the AMD ISAs of its first configure after a card or `SR_AMD_ARCH` changed (`cmake_arguments.py`, `configure_stamp.py`).
- 2026-12-26 — cli: Raised sushicore to 0.29.4, whose build gate stands before the driver of SushiSYCL and counts its memory (`cli/pyproject.toml`).
- 2026-12-26 — execution: Added graph replay on the CPU of SushiSYCL; an opted-in graph ran there as a chain (`replays_on()`).
- 2026-12-26 — cli: Fixed `sr bench graph_runtimes --contenders` compiling the contenders without reading the `build_jobs` key (`graph_runtimes_bench.py`).
- 2026-12-25 — cli: Raised sushicore to 0.29.3, whose toolchains let Linux link a program again only when something changed (`cli/pyproject.toml`).
- 2026-12-25 — cli: Fixed `sr build` and `sr test` ignoring the `build_jobs` config key, and raised sushicore to 0.29.0 (`cli/sushiruntime/services/`).
- 2026-12-25 — distributed: Fixed a master that stopped without a word to its workers; it says GOODBYE, and a worker with `--no-reconnect` ends as `WorkerEnd::MasterLeft` with exit code 0, not 5 (`PeerDeparture::dismiss_all()`).
