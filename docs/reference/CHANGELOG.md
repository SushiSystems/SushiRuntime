# Changelog

## Unreleased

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

## v0.7.2 — 2026-11-24

- 2026-11-23 — tests: The worker-agent rig waits for the HELLO of the new connection, which a worker that reconnects on its own can send before the rig counts; the pull test leaves quarantine (RW-174, KI-50, `test_worker_agent.cpp`).
- 2026-11-24 — cli: Required SushiCore 0.17.1 with no upper bound and pinned SushiLog and SushiProfiler 0.5.2, which install beside it (`pyproject.toml`, `sushistack.deps.toml`).
