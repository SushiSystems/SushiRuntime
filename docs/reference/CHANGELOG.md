# Changelog

## Unreleased

## v0.13.2 — 2026-12-30

- 2026-12-30 — device: Fixed silently wrong values on intel-llvm when two `Runtime` objects of a process ran one kernel at once and one replayed, tested on the CPU: each now has its own SYCL context per platform (`platform_contexts.cpp`).
- 2026-12-30 — device: Changed which memory a kernel may read: USM of a `sycl::queue` you made, or of another `Runtime`, is in another context; allocate it with `runtime.advanced().queue(device)` (`INTEGRATION.md`).
- 2026-12-30 — device: Changed the start of each further `Runtime` of a process on DPC++'s CPU device: it compiles its kernels again; `SYCL_CACHE_PERSISTENT=1` keeps them on disk (`INTEGRATION.md`).
- 2026-12-30 — cli: Changed `sr test` to keep the kernels compiled for the CPU in `sycl_cache/` of the build tree (`CLI_GUIDE.md`).
