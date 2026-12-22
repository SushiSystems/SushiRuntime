# Correctness

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-7 | P1 | open | Detect a `Buffer` moved after it was recorded | the liveness guard reports a recorded `Buffer` that moved (finding H4 of the code and architecture review document in the version history) |  |  |  | 2026-10-19 |
| B-155 | P1 | open | Plan a buffer another run holds against that run's end state | Two graphs on one buffer, planned and run from two threads at once, leave every interval with a valid space |  | `modules/engine/coherence/README.md` |  | 2026-11-16 |
| B-222 | P1 | open | Find the access violation in the hardware partition suite's runtime creation | Large_PartitionHardware sets up in 20 consecutive large-tier runs with the cause named |  | `tests/surface/api/graph/plumbing/test_region_composer/test_partition_hardware.cpp` |  | 2026-12-07 |
| B-238 | P1 | open | A host_task that throws after Medium_FluentAPI hangs api medium shard 0 one run in four | Twenty runs of the api medium shard 0of8 pass, and the wait that hung is named |  | `tests/surface/api/graph/plumbing/test_step_driver/test_step_driver.cpp` |  | 2026-12-16 |
