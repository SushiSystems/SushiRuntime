# General

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-1 | P2 | decision | Reconcile `AGENTS.md` with the delegation rule | `AGENTS.md` and the owner's delegation rule agree on whether a subagent runs `sr` |  |  |  | 2026-10-19 |
| B-4 | P2 | decision | Choose how a host read of Shared memory during a run is made safe | the owner has chosen a read that waits on the owning queue, a debug-build guard that reports the access with its call site, or the documented rule that a… |  |  |  | 2026-10-19 |
| B-5 | P2 | decision | Choose the install path for `sr` under WSL | a WSL shell has a documented way to install and run `sr` |  |  |  | 2026-10-19 |
| B-6 | P2 | decision | Rule on the public-surface reshapes of the API review | the owner has ruled on each reshape, each a breaking change of its own |  |  |  | 2026-10-19 |
| B-57 | P2 | decision | Decide what goes of the leftovers in git and on disk | the two stash entries of 2026-06-20, `.superpowers/` and the unmerged branch `pre-clean-main` are each kept or deleted by the owner |  |  |  | 2026-10-19 |
| B-204 | P3 | open | A slow-case rerun charges SYCL adapter loading to its first small case | a limitation chosen on purpose; the detail file gives the reason |  | `modules/foundation/test_runner/source/test_main.cpp` |  | 2026-11-16 |
| B-235 | P2 | open | Make every graph_runtimes sample last at least 1 ms | No default row times a sample under 1 ms; short workloads raise their steps per sample, and the README's table says so |  | `applications/benchmarks/graph_runtimes/README.md` |  | 2026-12-15 |
| B-236 | P2 | blocked | Re-measure BENCHMARKS.md and claim a lead only where it clears the noise rule | Every stated lead has non-overlapping quartiles and a gap above the run-to-run gap; the page follows recorded-results.md | B-235 | `docs/reference/BENCHMARKS.md` |  | 2026-12-15 |
