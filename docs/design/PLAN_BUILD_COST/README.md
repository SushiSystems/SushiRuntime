# Plan build cost

**Status:** Open — phases 1-8 to be verified
**About:** What recording and compiling a task graph costs per node and per build, and how it is kept low.
**Modules:** `modules/engine/graph`, `modules/engine/dependency_tracking`

## Problem

A caller that records one operation, runs it and records the next pays a full plan build for
every operation. SushiBLAS does this for a single call, and its benchmarks put the fixed cost of a
recorded and run operation 15 to 20 microseconds above the same kernel submitted to the device
library directly. A training step that records about a thousand operations pays that sum on every
step whose recording changed.

Nothing measures this cycle. `benchmark_graph.cpp` and `benchmark_run_overhead.cpp` record a graph
once and run it many times, so neither sees a build.

Reading the path a build takes shows where a build spends work that does not depend on the graph:

- `PlanCache::build` constructs a `TaskGraph` each time. Its `DependencyTracker` holds 1024
  cache-line-aligned shards, 64 KiB that is zeroed on construction, and makes its own
  `EpochManager`.
- `DependencyTracker::reset()` walks all 1024 shards whether or not any holds history. A build
  through the splice path runs it twice: once in `take_nodes()` and once in `finish_compile()`.
- `finish_compile()` builds an `unordered_map` from node to in-degree for its cycle check on every
  compile, a one-node graph included.
- A node costs one `NodeEntry` and two `RawNodeEntry` heap blocks while it is recorded, and each
  access costs one `AccessNode`. All four are freed again before the build returns.
- `DependencyTracker::resolve` walks the access history of a shard until it meets a write that
  covers the new region. Disjoint regions of one buffer never cover each other, so recording `N`
  tiles of a buffer walks `N * (N - 1) / 2` history entries.

What each of these costs in time is not known. The reading gives the work done, not its share of
the 15 to 20 microseconds.

## Solution

The build path does work in proportion to the graph it is given, and a build of a small graph
allocates nothing that an earlier build already allocated. Every change is behind an interface the
callers already use, so no public name moves.

The order is fixed by evidence: the benchmark of the cycle comes first, and each later phase states
its gain against it. A phase whose gain the benchmark does not show is withdrawn, not kept.

Reusing a whole plan when the recording has the same shape is the plan cache's subject and is
designed in [plan reuse](../LAYERED_EXECUTION/PLAN_REUSE.md).

## Literature review

None.

## Design

### The benchmark (phase 1)

`tests/surface/api/graph/benchmark_plan_cycle.cpp` times four cycles on one graph, each for 1,
16 and 256 nodes:

| Row | What one iteration does |
| --- | --- |
| `rerun` | Runs a plan that is already built. The floor. |
| `rebuild` | Clears the graph, records the same nodes again and runs. What SushiBLAS does; the plan is [reused](../LAYERED_EXECUTION/PLAN_REUSE.md). |
| `rebuild_changed` | As `rebuild`, with a rule renamed each time, so the plan is built. |
| `tiles` | As `rebuild_changed`, with each node writing a disjoint region of one buffer. |

It prints the host time per node. The difference between `rebuild_changed` and `rerun` is the build
cost this topic owns. The zones `plan.build`, `plan.compile`, `plan.prepare` and `plan.classify` split
it when the profiler is on.

### A tracker that knows whether it holds history (phase 2)

`DependencyTracker` counts the accesses it holds. `resolve()` raises the count, and `reset()`
returns at once when the count is zero. A reset of an empty tracker then costs one load, so the
second reset of a build and the reset of a graph that recorded no access cost nothing.

The count is one `std::atomic<std::size_t>`, raised with `fetch_add` in `resolve()`. `reset()` runs
only after compilation has finished, as it does today, so it reads the count without a race.

### A task graph that is used again (phase 3)

`TaskGraph` gains `restart()`: it drops any node left from a build that did not compile, resets the
tracker and returns the registration counter to zero. After `restart()` the graph behaves as a
newly constructed one, and the same registration indices are issued for the same recording.

`PlanCache` owns one `TaskGraph` for its lifetime and calls `restart()` at the start of each
build. The 64 KiB tracker and its epoch manager are then allocated once per cache.

Set aside: a pool of task graphs shared by all caches. A cache builds on one thread at a time, so
it never needs a second graph, and a shared pool would add a lock to the build path.

### A cycle check that costs what the graph can hide (phase 4)

A cycle needs an edge between two nodes of the graph. When every node is a root, no node has a
predecessor, so no such edge exists and the check has nothing to find. `finish_compile()` skips it
in that case, which covers every one-node graph and every graph of independent nodes.

For the graphs that are checked, the map from node to in-degree becomes a vector of pairs sorted by
node address and searched by bisection. It is one allocation in place of one per bucket chain, and
the answer is the same.

### Recording entries from a block (phase 5)

`NodeEntry`, `RawNodeEntry` and `AccessNode` are small records with one owner each, the graph or
the tracker, and all of them die before the build returns. Each owner takes them from a block list
it keeps: a block of 64 records is allocated when the list runs out, a record is handed out by
advancing an atomic index, and `restart()` or `reset()` rewinds the list without freeing it.

The records stay lock-free to obtain. A thread that finds the block full allocates the next block
and links it with a compare-and-swap; the loser of that race frees its block and uses the winner's.

`AccessNode` is retired through the epoch manager today because a concurrent `resolve()` may still
be walking a chain when another thread pushes. Rewinding happens only in `reset()`, which runs
after recording has finished, so no reader exists and the records need no retirement.

`Node` itself is not pooled. It is reference-counted and outlives the build inside the compiled
plan, so its lifetime is the plan's.

Set aside: one arena for all three record types. The graph and the tracker are separate modules,
and an arena shared between them would make each depend on the other's lifetime.

### History by buffer, then by interval (phase 6)

A shard holds one history per buffer, so an access never meets the history of another buffer that
hashes beside it.

Each buffer's history is an interval index: a treap of writes and a treap of reads, keyed by
offset, each node holding its end and the largest end below it. An access is ordered after the
overlapping accesses no older than the newest write that contains it, which is exactly the set a
walk back through the history finds. A write of the whole buffer empties both trees before it is
inserted, since it contains every later region.

Accesses are never trimmed. One that later partial writes cover between them is still a predecessor
of a region none of them contains: after writes of `[0, 20)`, `[0, 10)` and `[10, 20)`, a read of
`[5, 15)` is ordered after all three.

| Recording | Cost of one access |
| --- | --- |
| `N` disjoint tiles of one buffer | `O(log N)` expected |
| Repeated whole-buffer access | `O(1)` for a write, the reads since the last write for a write after them |
| Overlapping partial writes | `O((k + 1) log n)`, `k` the overlapping accesses since the last whole write |

A flag per buffer, taken with one exchange and released with one store, keeps `resolve()` safe from
several threads. The cover rule reads a consistent history of the buffer, which a lock-free tree
does not give. Two buffers never share a flag, and the order threads take it defines which access
is earlier.

`reset()` clears only the shards of the buffers it visits through `RecordBlocks::for_each()`.

### One position for a node

A node's accesses are resolved one buffer at a time, so two threads recording two nodes that cross
on two buffers could each be ordered before the other, and the graph would not compile. Every node
therefore takes one position in a total order before any of its accesses resolves, and every edge
the tracker adds runs from the lower position to the higher. Edges that only climb a total order
cannot close a cycle.

A node that reaches a buffer after a node placed later than it becomes that node's predecessor: the
edge is added to a node already recorded, which is allowed until the graph is compiled. Adding an
edge takes a lock keyed by the predecessor, since two threads may now add edges from one node.

Recording from one thread gives the edges it gave before. Recording from several can add an edge
that another already implies, and a whole-buffer write empties the index only when its node is the
only one in flight.

### Single-device fast path in placement and coherence (phase 7)

`plan_region_coherence` (`modules/engine/graph/source/region_coherence.cpp:102`) returns early only
when `devices().count() < 2`. On any workstation with both a GPU and a CPU (`devices().count() ==
2`), a single-device graph still allocates `CoherencePlanner`, two `std::set` objects,
`USMInstanceAllocator`, and `DirectoryPlannedNodeFactory`. `GraphPartition::answer`
(`modules/engine/graph/source/graph_partition.cpp:56`) similarly constructs `planning_executors()`
and `make_graph_partition_problem` even when every node is bound to device 0 with no rules or
splits.

Phase 7 is gated on phase 1's `benchmark_plan_cycle` profiling zones (`plan.partition` and
`plan.coherence`) showing a share over 1 microsecond per node on a single-device graph. One pure
predicate `all_nodes_on_single_device(nodes, default_device, placement_rules, buffer_homes)` in
`modules/engine/graph/` checks both modules' invariants in one place: no placement override, no
split, no remote worker, and every referenced buffer already resident on that device with no dirty
home elsewhere. When it holds, `GraphPartition::place` stamps `default_device` in one linear pass
with zero heap allocations and `plan_region_coherence` returns an empty `CopyPlan`. Any buffer
whose current home differs returns `std::nullopt` and runs the full `CoherencePlanner`.

### Reusable arena and dense node-indexed build tables (phase 8, Tier 2)

After phase 7 cut 256-node `rebuild_changed - rerun` from 3.39 us/node to 1.04 us/node, each node
still spends roughly 4,000 CPU cycles during plan rebuilds. Before touching code, phase 1's zone
breakdown will attribute the remaining 1.04 us/node across heap allocations, hash-map hazard tables,
and topological ordering; phase 8 then replaces per-build hash maps and node vectors with a reusable
bump arena, flat `node_id`-indexed arrays, and inline small-vector fan-in buffers targeting
0.20 to 0.30 us/node.

## Phases

| Id | Phase | State |
| --- | --- | --- |
| 1 | A benchmark of the record, build and run cycle. Done when: benchmark_plan_cycle prints the host time per node of rerun, rebuild and tiles at 1, 16 and 256 nodes. | planned |
| 2 | A tracker that knows whether it holds history. Done when: a test resets an empty tracker and a filled one, and the rebuild row states the gain. | planned |
| 3 | A task graph used again. Done when: a test shows restart() issues the indices a new graph issues, and PlanCache constructs one TaskGraph in its lifetime. | planned |
| 4 | A cycle check that costs what the graph can hide. Done when: a graph of independent nodes compiles without the check and every cycle test still refuses its cycle. | planned |
| 5 | Recording entries from a block. Done when: a second build of the same recording allocates no NodeEntry, RawNodeEntry or AccessNode. | planned |
| 6 | History by buffer. Done when: an access walks only its own buffer's history, the edge tests pass unchanged, and the tiles row states what remains. | planned |
| 7 | Single-device fast path in GraphPartition and plan_region_coherence, gated on phase 1 showing a share over 1 us per node. Done when: a single-device graph on a two-device runtime produces the same placement and CopyPlan as the full planner and cuts rebuild_changed host time. | built |
| 8 | Reusable bump arena, dense node-indexed build arrays, and small-buffer fan-in for plan rebuilds (Tier 2, gated on zone profiling). Done when: 256-node rebuild_changed - rerun drops from 1.04 us/node toward <= 0.30 us/node with identical compiled plans. | planned |

## Open questions

- What share of the build is `GraphPartition::place` and `plan_region_coherence` on a single-device
  graph? Phase 1's `plan.partition` and `plan.coherence` zones answer it and gate phase 7.
