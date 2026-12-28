# Changelog

## Unreleased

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
