# Build throughput

**Status:** Open — phases 1-6 to be verified
**About:** SushiBuild policy adoption, opt-in header checks, bounded SYCL linking, compute-GPU targeting, shared PCH and test kernel consolidation
**Modules:** `cmake`

## Problem

SushiRuntime is the SYCL foundation beneath SushiBLAS, SushiAI and SushiEngine, so every build
inefficiency here hits both SushiRuntime development and every downstream consumer's `pkg-*`
rebuilds. Existing `.ninja_log` recordings (summing latest recorded durations per edge rather than
a single clean wall run) show 86.1 CPU-min in `build/default-debug`, 163.7 CPU-min in
`build/default-release`, and 23.8 to 41.3 CPU-min in `pkg-*` Release builds. Five concrete defects
explain most of that cost.

1. **Unconditional standalone header checks consume 39% to 47% of every build.**
   `cmake/SushiRuntimeModule.cmake` calls `sushiruntime_add_header_check()` whenever
   `SR_BUILD_TESTS OR NOT ARG_INTERNAL`. In `build/default-debug`, 476 of 1,210 compiled object
   files (39.3%) are generated `header_check/*.cpp` units. Even in consumer package builds
   (`build/pkg-ff7425502c8c`), 186 of 395 compiled objects (47.1%) are header-check units that never
   enter `sushiruntime.dll`.
2. **83 to 102 test device units vs. 2 library device units.** The shipped `sushiruntime.dll`
   compiles only 2 device sources (`runtime_probe_kernels.cpp` and `probed_replay_costs.cpp`), yet
   `default-debug` runs 83 test device compiles (27.6 CPU-min) and 25 device links (184 s), while
   `default-release` runs 102 test device compiles (44.4 CPU-min) and 31 device links (295 s,
   `sushiruntime.dll` = 128.3 s).
3. **Serial SYCL device linking and unconditional executable device links.**
   `cmake/SushiRuntimeSyclTarget.cmake` sets no `-fsycl-max-parallel-link-jobs` flag, so clang
   compiles every split device module serially (1 job per link). In addition,
   `sushiruntime_apply_sycl()` attaches `${device_link}` to every `EXECUTABLE` regardless of whether
   it contains any `DEVICE_SOURCES`.
4. **Multi-vendor GPU auto-detection can emit an unwanted integrated-GPU backend.**
   `cmake/gpu/DetectGpu.cmake` targets every vendor whose toolkit and hardware probe answer. On a
   workstation with a discrete NVIDIA GPU and an integrated AMD display GPU, installing ROCm tools
   causes auto-detection to add a third full device pass (`amdgcn-amd-amdhsa`) on top of `spir64`
   and `nvidia_gpu_sm_86`.
5. **Duplicated CMake policy, stale launcher path, zero PCH and zero unity test batching.**
   `CMakeLists.txt` requires CMake 3.20 and duplicates `cmake/SushiRuntimeVcpkg.cmake`,
   `cmake/BuildPolicy.cmake` and `cmake/SushiRuntimeSyclTarget.cmake` instead of
   `include(SushiBuild)`. `build/default-debug/CMakeCache.txt` points `build_gate.py` at an
   installed `site-packages` copy rather than the workspace `sushicore`, and all 997 host compiles
   (395 test host units in Debug, 582 in Release) run without PCH, unity batching or `ccache`.

## Solution

Adopt `include(SushiBuild)` from `sushicore`, gate header checks behind an opt-in switch, bound
parallel SYCL link jobs, refine GPU auto-detection for development machines, and consolidate
repeated test kernels alongside shared PCH and host test unity batching.

- Upgrade `CMakeLists.txt` to CMake 3.29 and call `include(SushiBuild)`, keeping only SushiRuntime's
  toolchain-selection logic (`cmake/Sycl.cmake`, `cmake/gpu/*`), exported deterministic-FP contract
  (`cmake/Determinism.cmake`) and module tier table (`cmake/SushiRuntimeTiers.cmake`).
- Gate `sushiruntime_add_header_check()` behind `SR_HEADER_CHECKS` defaulting to `OFF` (or a
  dedicated non-default target through `sushicore`'s shared header-check module), cutting ~47% of
  package compiles and ~39% of Debug compiles immediately.
- Route SYCL targets through `sushicore`'s updated `SushiSyclTarget.cmake` so device links use
  bounded `-fsycl-max-parallel-link-jobs` and executables with zero device sources use host-header
  mode without `-fsycl` linking.
- Add a discrete-first policy or explicit integrated-GPU exclusion flag in `cmake/gpu/DetectGpu.cmake`
  for `SR_GPU_BACKEND=auto` development builds while keeping full multi-vendor selection available
  explicitly and in release/CI jobs.
- Extract repeated fixture kernels across the 83 test device units into one compiled internal test
  kernel helper module, and apply `REUSE_FROM` shared PCH to host library and test targets. Unity
  batching across multi-file test modules requires resolving anonymous-namespace constant and helper
  name overlaps (found in 11 of 33 multi-file test modules) with compiler verification before
  enabling `UNITY_BUILD`.

## Literature review

- **John Lakos, *Large-Scale C++ Software Design* (Addison-Wesley, 1996).** Header self-containment
  checks are verification tests, not inner-loop build artifacts; running them in a dedicated check
  target preserves the invariant without slowing every developer and package build.
- **Intel oneAPI DPC++ / SYCL Offload Reference.** Parallel device codegen jobs
  (`-fsycl-max-parallel-link-jobs`) eliminate serial `ptxas` bottlenecks during `sushiruntime.dll`
  and test program links.

## Design

### SOLID boundaries

- **Single Responsibility (verification vs. production build).** `cmake/SushiRuntimeModule.cmake`
  currently couples every module declaration to an unconditional `OBJECT` header-check target.
  Separating header-check registration behind `SR_HEADER_CHECKS` (default `OFF`) keeps package and
  development builds focused on shipping and testing code while CI and verification runs keep full
  header-isolation enforcement.
- **Open/Closed (`cmake/gpu/DetectGpu.cmake`).** Vendor strategy files (`Cuda.cmake`, `Rocm.cmake`,
  `IntelGpu.cmake`) already follow Strategy. Adding a device-class filter (discrete compute GPU vs.
  integrated display adapter) in `DetectGpu.cmake` when `SR_GPU_BACKEND=auto` prevents an
  incidental integrated adapter from adding a third compiler pass without altering any vendor file.
- **Interface Segregation (`sushiruntime_apply_sycl`).** Distinguish host-header consumers
  (including `<sycl/sycl.hpp>` to hold queues or buffers passed into `sushiruntime.dll`) from
  device-compiling targets (`DEVICE_SOURCES`). Host-only tests and examples stop paying SYCL device
  link passes.
- **Compiled test kernel fixture (`tests/`).** Many of the 83 `DEVICE_SOURCES` test files submit
  tiny fill, add or sleep kernels purely to test graph ordering, transfers or replay. Moving those
  shared probe kernels into one internal `TEST_ONLY` device helper compiled once converts the bulk
  of test `.cpp` files into plain host units eligible for PCH reuse and unity batching.
- **Dependency Inversion (`cmake/`).** Adopt `include(SushiBuild)` for `LLD` linking, ABI pinning,
  `-gline-tables-only`, sanitizers, shared PCH and unity test helpers. Keep `cmake/Sycl.cmake` and
  `cmake/gpu/` as SushiRuntime's unique responsibility (selecting the SYCL toolchain and publishing
  `SushiRuntime::gpu_offload` for the rest of the stack).
- **One file per SYCL toolchain (`cmake/sycl/`).** What a toolchain needs before `project()`, how it
  spells the devices, which units take its device pass, the libraries it runs with and the tests that
  fail on it alone are answers of its own file, and `sycl/Toolchains.cmake` lists the files and the
  questions. The shared files ask and compare no name, so a fifth toolchain is two files and one
  line. `sycl/package/<File>.cmake` provides `IntelSYCL::SYCL_CXX` and `add_sycl_to_target()` to this
  tree and is installed for a consumer, so both take the same path. The GPU vendors of
  `gpu/DetectGpu.cmake` are declared the same way.

### Alternatives set aside

- **Deleting header checks outright.** Rejected because standalone header compilation catches
  missing `#include` lines and internal-module leaks before install; gating them behind
  `SR_HEADER_CHECKS OFF` (matching SushiBLAS's `SB_HEADER_CHECKS`) preserves the check for CI and
  explicit verification runs.

### The toolchains move to sushicore (phase 6)

`cmake/Sycl.cmake` stayed here because SushiRuntime alone chose the toolchain. The owner asked for
the choice in SushiBLAS, SushiAI and SushiEngine too, and sushicore's
[SYCL_TOOLCHAINS](https://github.com/SushiSystems/SushiCore/blob/main/docs/design/SYCL_TOOLCHAINS/README.md) designs it: one Python class and one CMake file per
toolchain, both in sushicore, and one choice that goes down with the build. The four files of
`cmake/sycl/` and `cli/sushiruntime/toolchains/` are where they start. The tests set aside per
toolchain, the detection of the GPUs and the package files a consumer without sushicore reads stay
here. `sr toolchain` and `SR_SYCL_TOOLCHAIN` keep their meaning.

## Phases

| Id | Phase | State |
| --- | --- | --- |
| 1 | Adopt include(SushiBuild) on CMake 3.29 and point build_gate to the workspace sushicore | building |
| 2 | Gate 476 standalone header checks behind SR_HEADER_CHECKS OFF via SushiHeaderChecks | building |
| 3 | Apply bounded SYCL parallel link jobs and drop device links from host-only executables | building |
| 4 | Refine DetectGpu auto-detection so development builds skip unused integrated GPUs | building |
| 5 | Consolidate shared test kernels out of 83 test device units and enable shared PCH and host test unity batching | building |
| 6 | Take the toolchain classes and their CMake files from sushicore. Done when: cli/sushiruntime/toolchains/ is gone, cmake/sycl/ holds the tests set aside and the package files alone, and the toolchain tests pass unchanged | planned |

## Open questions

- **Default for `SR_GPU_BACKEND=auto` on hybrid NVIDIA + AMD iGPU hosts.** Confirm whether `auto`
  should skip integrated GPUs when a discrete compute GPU is present, requiring explicit
  `SR_GPU_BACKEND=cuda;rocm` to build both on a developer workstation.
- **CI job for `SR_HEADER_CHECKS=ON`.** Confirm which CI lane runs `SR_HEADER_CHECKS=ON` so
  header self-containment stays continuously enforced once off by default locally.
