# Phase 1: Merge and adopt (the free win)

**Runtime side: done.**
1. Merged and tagged `v0.2.0`; `CMakeLists.txt` and
   `modules/foundation/core/include/SushiRuntime/core/version.hpp` both read 0.2.0.
2. TODO #33 (EventPolling `Task*`→`Node*` downcast) is closed: `Task::on_complete(ReadySink&)` +
   `record_completion()`, called from `modules/engine/scheduler/include/SushiRuntime/scheduler/event_polling.hpp:426,457`.
3. The doc truth pass ran. `TODO.md` (now the todo document in the version history) and these pages were reconciled against the tree;
   the code and architecture review document in the version history carries per-finding status.

**Engine side (filed here because the backbone-head relationship is one program).**
4. **Closed by an owner ruling of 2026-12-17.** SushiEngine stopped work on its legacy physics,
   matter, water, and atmosphere solvers in favour of one unified continuum architecture
   (`docs/design/CONTINUUM/README.md`). They still build and run until that topic's phase 10
   removes them; `runtime_graph_builder.hpp` and P8 rigid-body island adoption get no further work.
5. **Active engine adoption targets `CONTINUUM` and `ECS`**, each with an instantiating TU (P5):
   `sized_from_device` for dynamic tile/particle/chunk pipelines, `DynamicGraph` regions for active
   domain tiles and ECS archetypes, `run_async` + Phase 2b external timeline semaphores for
   `CONTINUUM`-to-Vulkan overlap, and Phase 7 `add_download` for 1-tick pipelined diagnostic
   readback.

**Proof.** Engine conformance and `CONTINUUM`/ECS suites pass against tagged `v0.2.0`;
`compile_count() == 1` invariants hold across steady-state ticks.
