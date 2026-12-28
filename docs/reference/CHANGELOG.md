# Changelog

## Unreleased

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

## v0.11.0 — 2026-12-25

- 2026-12-25 — distributed: Fixed the first task after `Cluster::wait_for_workers()` being lost for the liveness timeout when it reached the worker before its `WELCOME` (`worker_admission.cpp`).
- 2026-12-25 — cli: Fixed a tree keeping its first compiler when a newer bundle or the build above named another; the configure stamp holds the compiler the build settled on (`configure_stamp.py`).
- 2026-12-25 — cli: Split the service behind the project commands of `sr` into one module per job (`cli/sushiruntime/services/`).
- 2026-12-25 — cli: Fixed the package of a SushiRuntime built for one AMD GPU being reused with another `SR_AMD_ARCH`; the package key holds it now (`cli/sushistack.deps.toml`).
- 2026-12-25 — toolchains: Moved the SYCL toolchains to sushicore, one Python class each and one CMake file for the build and one for the package; `sr toolchain` is its command now (`cli/sushiruntime/`, `cmake/Sycl.cmake`).
- 2026-12-25 — cmake: Changed the CMake variable `SR_SYCL_TOOLCHAIN` to `SUSHI_SYCL_TOOLCHAIN`; the environment variable of the old name still chooses the toolchain of `sr` (`cmake/Sycl.cmake`).
- 2026-12-25 — cmake: Fixed the first configure on AdaptiveCpp compiling for the CPU alone; its package was found before the GPUs were (`CMakeLists.txt`).
- 2026-12-25 — cli: Added a build tree per toolchain, such as `build/sushisycl-debug`, and `sr clean --toolchain`; a `--build-dir` tree of another toolchain is refused (`build_trees.py`).
- 2026-12-25 — cli: Refused an unknown `toolchain` in the configuration; intel-llvm was built in its place before (`cli/sushiruntime/config.py`).
- 2026-12-25 — cli: Removed the C compiler setting and its variable `SR_CC`: the project compiles no C (`config.py`).
- 2026-12-25 — licensing: Wrote the licence box of 144 older files as the licence tool writes it, so a run of the tool changes no file (`modules/`, `tests/`).
- 2026-12-25 — api: Added `sycl_toolchain()`, the SYCL implementation the library was compiled with; `graph_runtimes` calls it in place of reading the toolchains' macros (`sycl_toolchain.hpp`).
- 2026-12-25 — tests: Ran the tests of errors that only SYCL's asynchronous handler sees on SushiSYCL too; they ran on DPC++ alone (`tests/surface/api/`, `tests/foundation/sycl/`).
- 2026-12-25 — execution: Told file spaces from the host's and the devices' by their id, in place of a cast to the class (`runtime_memory_spaces.cpp`).
- 2026-12-25 — topology: Gave the thread binding and the host memory probe one file for Windows and one for POSIX, in place of a branch in each (`modules/platform/`).
- 2026-12-25 — sycl: Named AdaptiveCpp and its version in the profile's `sushiruntime.sycl_toolchain` fact and in the rows of `graph_runtimes`, which said `unknown` (`modules/foundation/sycl/`).
- 2026-12-25 — graph_runtimes: Named SushiSYCL and its version in the rows it measures, which said `unknown` (`applications/benchmarks/graph_runtimes/`).
- 2026-12-25 — tools: Taught the device-source check the lists kept in CMake variables, and took the device pass from the four units it found without a kernel (`tools/layering/`).
- 2026-12-25 — cmake: Fixed `ACPP_TARGETS` keeping the GPUs of the first configure; a value the caller states still wins (`CMakeLists.txt`).
- 2026-12-25 — sycl: Gave the backend names and the host USM answer of a SYCL toolchain one header each, in place of copies in four modules and four tests (`modules/foundation/sycl/`).
- 2026-12-25 — toolchains: Added SushiSYCL as the fourth SYCL toolchain, `sr toolchain sushisycl` (`cli/sushiruntime/`).
- 2026-12-25 — api: Skipped the allocation baseline on SushiSYCL where the counter does not see its library (`test_sushiruntime.cpp`).
- 2026-12-25 — execution: Removed a helper of the engine tests that no test called (`test_execution_engine.cpp`).
- 2026-12-25 — profiling: Named SushiSYCL and its version in the `sushiruntime.sycl_toolchain` fact, which read `unknown` (`runtime_environment.cpp`).
- 2026-12-25 — execution: Granted peer access on every SYCL that has the extension, not on DPC++ alone (`runtime_transfer_paths.cpp`).
- 2026-12-25 — memory_exchange: Added the import of external memory on SushiSYCL, which has the functions without the bindless images (`external_memory_extension.hpp`).
- 2026-12-25 — cli: Added `sr test --build-dir`, which runs the tests of a tree `sr build --build-dir` built (`cli/sushiruntime/cli.py`).
- 2026-12-24 — sycl: Added a benchmark of the library's wait beside the event's own, which lends a CPU device the thread that waits (`benchmark_event_wait.cpp`).
- 2026-12-24 — guides: Named the case in which a program's own `sycl::event::wait()` stops it beside a graph run on a CPU device, and what to call in its place (`INTEGRATION.md`).
