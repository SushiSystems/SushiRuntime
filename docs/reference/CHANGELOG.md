# Changelog

## Unreleased

## v0.13.2 — 2026-12-30

- 2026-12-30 — device: Fixed silently wrong values on intel-llvm when two `Runtime` objects of a process ran one kernel at once and one replayed, tested on the CPU: each now has its own SYCL context per platform (`platform_contexts.cpp`).
- 2026-12-30 — device: Changed which memory a kernel may read: USM of a `sycl::queue` you made, or of another `Runtime`, is in another context; allocate it with `runtime.advanced().queue(device)` (`INTEGRATION.md`).
