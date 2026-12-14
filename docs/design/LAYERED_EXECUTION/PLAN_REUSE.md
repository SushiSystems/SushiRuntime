# Plan reuse

A page of [layered execution](README.md). It says when `PlanCache` keeps a compiled plan for a
recording that was cleared and made again. What a build costs when it does happen is the subject of
[plan build cost](../PLAN_BUILD_COST/README.md).

## The problem

`PlanCache::stale` compares the recorder's generation with the generation the plan was built at.
Every recorded node, rename and `clear()` advances the generation, so a caller that clears its
recorder and records the same work again gets a full build: replay, rule stamp, partition,
coherence plan, compile, prepare and chain classification.

A training loop and a solver tick record the same operations on the same buffers step after step.
Only what the kernels capture changes, a scalar or a pointer into the same allocation.

## The ruling

A plan is reused when the new recording has the shape of the one the plan was built from. The
plan keeps its nodes, edges, placement, copy plan and chain classification, and each node takes the
work of the new recording.

Reuse is decided by comparison, never by a hint from the caller. A recording whose shape differs in
anything gets a build, and so does one the comparison cannot judge.

## The shape of a recording

The shape is what the build reads to decide structure. Two recordings of equal shape compile to
plans that differ only in the work their nodes run.

| Part | Equal when |
| --- | --- |
| Nodes | The same count, in the same order |
| Rules | Each node belongs to the rule of the same position, and the rules have the same names |
| Kind and forms | `kind`, `host_form`, `submit_form` and `rebindable` are equal |
| Accesses | The read and the write regions are equal, element by element: handle, offset and length |
| Kernel pointers | `pointer_handles` and `pointer_homes` are equal |
| Stamp | Name, origin, operation and placement class are equal |
| Late bindings | Both nodes have controls or neither has, and the device count and base words and their indices are equal |
| State rules | The regions `state_access` gives are equal, and both or neither have live reads and live writes |
| Split | Neither node states one, until a split is data ([work sharing](../GLOBAL_HANDLE/WORK_SHARING.md)); then the splits are equal field by field |

No late value is read at build: the count, the base and the enable flag are read when a step runs,
so the rebind moves the new controls object onto the node and nothing is redone.

A State rule's regions are read again into lists the cache keeps, so an equal recording allocates
nothing. A State's current and next fields change places every step, so a recording matches only
after an even number of steps since the build; after an odd number the regions differ and the plan
is built.

A split is three callables today. The partitioner calls `regions` for every part at build, and a
callable cannot be compared, so a node that states one makes the recording unjudged.

`Detail::NodeShape` holds the parts of one node and is produced by `shape_of(const
NodeDescription&, const NodeStamp&)`, declared beside `add_described_node` in `node_emitters.hpp`.
A field `add_described_node` or an emitter copies from the description into the node is either in
`NodeShape` or is the work. The two stay in one file so that a field added to one is seen by the
other.

## Rebinding

`rebind_described_node(Node&, const NodeDescription&)` gives an existing node the work of a
description of equal shape: it replaces the node's work and rebuilds its kernel pointer slots. It
is declared beside `add_described_node` for the same reason as `shape_of`.

`PlanCache` keeps the shape of the recording it built from. When the generation differs,
`PlanCache::stale` is still true, and `PlanCache::build` first tries to reuse:

1. The other reasons for a build are checked as today: no plan, a dirty mark, a placement change, a
   copy plan that is not steady, a host write, a rebalanced partition. Any of them means a build.
2. The shape of the recorder is compared with the kept shape, node by node, stopping at the first
   difference.
3. On equality each recorded node is rebound in recording order, the plan is rearmed, and the built
   generation moves to the recorder's.
4. When no offload coordinator is installed (`offload_coordinator_ == nullptr`), `PlanCache::reuse`
   keeps the existing `CompiledGraph::chain_plan`, clears only `chain_plan.recorded` (because
   rebound closures capture new arguments), and skips `prepare()`, `classify_chain()`, and copying
   `registrations_`.
5. With an offload coordinator installed, each node's prepared state is cleared and `prepare()` and
   the chain classification run again, so a coordinator accepts `prepare()` more than once on the
   same nodes.

A reuse drops any recorded `command_graph` step (`chain_plan.recorded`); no update of a recorded
command graph is attempted.

`Graph::clear()` frees the work of every node, as it promises, and keeps the emptied plan for the
comparison. A recording made after it is compared like one made after `recorder().clear()`.

The comparison allocates nothing: it walks the recorder's descriptions against the kept shapes.

`PlanCache` counts reuses as it counts compiles, and the run report carries both, so a caller sees
which of the two a step paid for.

## What is set aside

- A hash of the shape as the first test. Comparing the parts stops at the first difference and
  costs no more than hashing them all.
- Reuse across caches, a table of plans keyed by shape. One cache serves one graph, and a second
  graph of the same shape is not a case any caller has shown.

## Skipping placement and coherence on one device

`GraphPartition::place` and `plan_region_coherence` run on every build. Their single-device fast
path (`all_nodes_on_single_device`) is designed in [plan build cost](../PLAN_BUILD_COST/README.md)
phase 7 and stays gated on phase 1's `benchmark_plan_cycle` zone measurements showing over 1
microsecond per node.
