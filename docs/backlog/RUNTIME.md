# Runtime

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-145 | P1 | open | Stop a task body on the funnel thread deadlocking on an unordered node | A body that waits on an unordered node under the funnel either runs or is refused with a named error, never deadlocks |  | `docs/design/GRAPH_REPLAY/SUBMIT_FUNNEL.md` |  | 2026-11-14 |
| B-259 | P2 | open | A planned graph of equal nodes steps 2.5 to 3.5 times slower than on the CUDA GPU alone | The three CUDA cases of Large_PartitionHardware pass on a machine with a CUDA and a HIP GPU, each within K_ALLOWED_RATIO |  | `modules/engine/coherence/source/directory_planned_node_factory.cpp` |  | 2026-12-29 |
