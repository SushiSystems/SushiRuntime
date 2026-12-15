# Structural debt

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-46 | P2 | open | Take the injector queues and time buckets out of `TaskScheduler` | each is a brick of its own, as task E0 of `docs/agent/2026_10_09_USABILITY_AUDIT/PLAN.md` did; `task_scheduler.cpp` holds 1 022 lines |  |  |  | 2026-10-19 |
| B-47 | P2 | open | Inject the sentinel in `ExecutionEngine::execute()` | `TaskGraph::compile()` returns a pure DAG |  |  |  | 2026-10-19 |
| B-48 | P2 | open | Turn on interprocedural optimisation | `cmake/` sets `INTERPROCEDURAL_OPTIMIZATION`, and PERF-7 and PERF-8 of the code and architecture review document in the version history are verified |  |  |  | 2026-10-19 |
| B-49 | P2 | open | See every new test fail | the 36 headers the break check skipped have tests seen failing |  | `docs/agent/2026_10_14_TEST_COVERAGE/REPORT.md` |  | 2026-10-19 |
| B-58 | P2 | open | Finish the layout steps of the usability audit | the library exports only its public symbols and every public header compiles alone |  | `docs/agent/2026_10_09_USABILITY_AUDIT/PLAN.md` |  | 2026-10-19 |
| B-200 | P3 | open | chain_replay, chained_run_mark, recorded_steps and submit_form headers have no mirror test | a limitation chosen on purpose; the detail file gives the reason |  |  |  | 2026-11-15 |
| B-232 | P2 | open | Narrow the comparison's runner and catalog interfaces, and share W4's graph setup | WorkloadRunner has no query one runner alone answers, ProgramCatalog names no build fact, and the record and rebuild runners share one W4 setup |  | `applications/benchmarks/graph_runtimes/harness/workload_runner.hpp` |  | 2026-12-15 |
| B-233 | P2 | open | Pick replay launches from a run's fixed count and submit them through one ChainReplay call | run_launches never calls the step predicate ahead of its step, and ChainReplay submits a step or a launch through one function |  | `modules/surface/api/source/layer_steps.cpp` |  | 2026-12-15 |
