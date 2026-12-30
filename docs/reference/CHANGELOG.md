# Changelog

## Unreleased

- 2026-12-30 — device: Fixed silently wrong values on intel-llvm when two `Runtime` objects of a process ran the same kernel at once and one replayed: each now has its own SYCL context per platform (`platform_contexts.cpp`).
- 2026-12-30 — device: Changed which memory a kernel may read: USM of a `sycl::queue` you made, or of another `Runtime`, is in another context; allocate it with `runtime.advanced().queue(device)` (`INTEGRATION.md`).

## v0.13.1 — 2026-12-30

- 2026-12-30 — cmake: Improved every `std::atomic` in a Windows build with clang++ 23, which called a function for each load and store: sushicore 0.32.3 compiles with `-mcx16` (`pyproject.toml`).
- 2026-12-30 — docs: Documented a defect still open: on intel-llvm under Windows two `Runtime` objects that run the same kernel at once, one of them with replay, can compute wrong values (`INTEGRATION.md`).
- 2026-12-30 — distributed: Fixed a crash on Windows when a sealed link encrypts or decrypts: the cipher's states could lie where a vector instruction cannot read them (`chacha20.cpp`).
- 2026-12-30 — cmake: Fixed a build on SushiSYCL leaving an NVIDIA GPU out on a machine without the CUDA toolkit, whose `nvcc` SushiSYCL does not run (`DetectGpu.cmake`).
- 2026-12-30 — cli: Changed `sr setup` to install the intel/llvm release v7.2.1 in place of a nightly, and Intel's OpenCL driver only for a toolchain that needs one (`pyproject.toml`).
- 2026-12-30 — ci: Added a job that builds SushiRuntime on SushiSYCL, on Linux and Windows, and runs its tests as often as the workflow's input `repeat` says, once by default (`ci.yml`).
- 2026-12-30 — cli: Added the install of SushiSYCL to `sr setup`, for a checkout on `sr toolchain sushisycl` (`sushistack.deps.toml`).
- 2026-12-30 — topology: Fixed the processor being device 0 on a machine with a GPU under SushiSYCL and AdaptiveCpp: it now comes after every GPU and accelerator, as on intel-llvm (`hw_discovery.cpp`).
