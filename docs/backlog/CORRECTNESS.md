# Correctness

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-7 | P1 | open | Detect a `Buffer` moved after it was recorded | the liveness guard reports a recorded `Buffer` that moved (finding H4 of the code and architecture review document in the version history) |  |  |  | 2026-10-19 |
| B-67 | P2 | open | Make `StateStopsOnAWindowPastTheEnd` pass under parallel test jobs | the cause of KI-17 is found, the test passes ten runs of the medium label at four jobs, and it leaves `SR_QUARANTINED_TESTS` |  |  |  | 2026-10-26 |
| B-75 | P2 | open | Make the five medium tests quarantined under AdaptiveCpp pass on its CPU backend | the five names leave SR_SYCL_QUARANTINED_TESTS of `cmake/sycl/AdaptiveCpp.cmake` and the Linux adaptivecpp job passes the medium label |  | `cmake/sycl/AdaptiveCpp.cmake` |  | 2026-10-29 |
| B-155 | P1 | open | Plan a buffer another run holds against that run's end state | Two graphs on one buffer, planned and run from two threads at once, leave every interval with a valid space |  | `modules/engine/coherence/README.md` |  | 2026-11-16 |
| B-160 | P2 | open | Find why a 4-byte Shared USM allocation is refused during a full test run | the cause is measured and fixed, and ten full sr test runs at 8 jobs pass the two death tests |  | `tests/surface/api/data/test_buffer.cpp` |  | 2026-11-17 |
| B-163 | P2 | open | Make the submit-zone enclosure test hold under an 8-job medium run | the cause is measured and ten sr test --label medium --jobs 8 runs pass Medium_RuntimeSession.ResolvesEverySubmitThreadToAnEnclosingZone |  | `tests/surface/profiling/test_register_profiler_parts/test_runtime_session.cpp` |  | 2026-11-17 |
| B-173 | P2 | open | Make the medium tests AdaptiveCpp failed in November pass on its CPU backend | the names of B-173 leave SR_SYCL_QUARANTINED_TESTS of `cmake/sycl/AdaptiveCpp.cmake` and pass in the adaptivecpp CI job |  | `cmake/sycl/AdaptiveCpp.cmake` |  | 2026-11-22 |
| B-223 | P2 | open | A run_async step waited for late can lose a span on oneAPI, with no drop counted | ARunAsyncStepWaitedForLateStillLandsInItsPeriod passes 200 shuffled runs on oneAPI and leaves quarantine |  | `tests/surface/profiling/test_register_profiler_parts/test_runtime_session.cpp` |  | 2026-12-09 |
