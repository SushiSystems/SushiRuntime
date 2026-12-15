# api/graph/plumbing: region_composer.hpp

The second part of [the plumbing page](README.md): the reference of RegionComposer.

## region_composer.hpp

### RegionComposer

RegionComposer owns the compiled sub-graph of every region, the cross-region edges per shared
allocation and the stitched plan. commit() receives the changed and the dropped keys and a callable
that returns a region's Recorder, so the composer depends on Recorder alone. Everything it owns
sits behind one pointer to `Detail::RegionComposerState`, which `source/region_composer.cpp`
defines and whose members the sections below describe. compiled_plan() is protected because the
test seam of the owning DynamicGraph reads it.

The composer keeps no answer about device timing. Every plan it publishes lists its nodes and carries the
node table, and each run decides whether it is timed, as a static graph's does.

### add_cross_edge

add_cross_edge() adds one cross-region edge from->to for base b. A node that gains an exported
successor stops being a leaf, so it drops its sentinel link; a node that gains a cross-region
predecessor stops being a root.

### remove_cross_edge

Removing an edge can take away the last exported successor of `from`. An intra-leaf with no
cross-region successor left is a true leaf again, so remove_cross_edge links it back to the
sentinel; the sentinel must wait for it.

### retire_covered

retire_covered() drops from `pins` every interval a later write fully covers, and the pin itself
once nothing of it is left live. A partially overwritten pin stays live, which can add a cross edge
and cannot drop one. The whole boundary layer errs that way, because an extra edge costs
parallelism and a missing one is a data race.

### rewire_base

rewire_base() derives, or derives again, the cross-region edges for one shared allocation. It is
self contained: it first un-wires the base's current edges, then walks the regions touching it in
ascending key order, threading the live writers and the pending readers through so RAW, WAR and WAW
are honoured and read/read stays parallel. Every hazard test compares byte intervals, so two regions
touching disjoint slices of one allocation gain no edge at all. A base whose endpoints include a
torn-down node is un-wired earlier by retire_regions(), while those nodes are still alive; the undo
inside rewire_base() then runs on an empty list and does nothing.

### rewire_base: live writers and pending reads

The live writers are the writes no later region has fully overwritten yet, and the pending reads are
the reads no later region has overwritten yet. Both accumulate and are not replaced wholesale,
because a region that writes one slice does not shadow an earlier writer of a different slice.

### rewire_base: one edge for RAW and WAW

A read-after-write and a write-after-write hazard share a source, an earlier write, and differ only
in what the consumer does with those bytes. One edge per producer and consumer pair therefore covers
both.

### teardown_region

teardown_region() removes a region's contribution to the shared structures: it drops its nodes from
the root set and the sentinel, and unregisters it from the bases it touched, marking each dirty. Its
cross-region edges must already have been undone. It then frees the region's node objects.

### commit: build first, change second

commit() works in two phases. It first builds every dirty live region into local storage with
build_region(), which replays the region's recorder and can throw. Up to that point the only member
it writes is the plan index counter, so a throw from a build leaves the regions, the cross edges,
the roots and the plan as the last commit left them, and the caller repeats the commit once the
recording is repaired. A region built before the one that threw is built again by that commit.
Each built region is stamped. `GraphPartition` (`source/graph_partition.hpp`) then partitions the work nodes of every live region, built and kept, as one `PartitionProblem` in region key then recording order, so the session's report holds the graph-wide plan; the partitioner runs again only when `problem_hash()` changed, and a kept region holding a node the new answer moves or cuts is built again in the same commit. Then
`plan_region_coherence()` (`source/region_coherence.hpp`) adds
the allocate, copy and free nodes of `engine/coherence`, and finish_region() reads its in-degrees,
roots, leaves and boundary summary; a refused plan fails the commit the same way. The hook prices
copies by the context's `transfer_cost()` and evicts by its `eviction_policy()` through
`ResidencyOptions`, so instances stay resident; the region stores the `CopyPlan` and a `HostWriteWatch`, a commit rebuilds
each region whose plan is not steady or whose watch saw a host write, as `coherence_replan_due(context)` reports, and each planned region adds one to `coherence_plan_count()`. `coherence_replan_due(context)` is also true when a horizon's `PartitionSession::rebalance()` put another plan in force for the graph's problem; the commit then rebuilds the regions of the nodes the new answer moves.

The second phase un-wires the allocations of the retired regions (retire_regions()), installs the
built ones (install_region()), wires every dirty allocation again (rewire_base()) and publishes the
plan (publish_plan()). These steps insert into sets and vectors and can throw `std::bad_alloc`
halfway. A RecomposeGuard covers them: when one throws, invalidate_plan() empties the plan's root
list, makes composed() return false and sets `recompose_everything_`. The next commit then builds
every region that is still live, frees all region state, edges and roots together with the old
sentinel (discard_every_region()), and installs and wires the whole graph from nothing.

The composer finds the live regions of that rebuild among the keys it still holds and the dirty
keys it is given, so the caller must pass the dirty and dropped keys of the commit that threw.
DynamicGraph::rebuild_plan() clears its two sets and frees the retired regions only after commit()
returns. Both the old and the new nodes of a dirty region are alive between the two phases.

### commit: cost

Building costs O(nodes of the dirty regions), and wiring costs O(boundary pins of the allocations
those regions and the dropped ones touch). Two steps cover the whole graph at every commit:
renumber_registration_indices() walks every node of every live region and allocates one map per
region, and publish_plan() copies the root list, O(roots). publish_plan() also lists every node again in `plan_.all_nodes` and builds the node table. commit() is the
stage zone `region.commit`. A commit of a composer whose chain is allowed also classifies the plan,
O(nodes + edges), in the fine zone `region.classify`; a commit with the chain off adds nothing.

### commit: the chain

allow_chain() sets whether a commit classifies the composed plan for the in-order chain; it is off until
called. publish_plan() then calls classify_plan(), which re-arms every node from the two-layer
baseline and calls `CompiledGraph::capture_base_state()`. That gives the plan what
`Internal::Execution::classify_chain()` reads, as a static graph's build does: each node's plan index
is its position in `plan_.all_nodes`, and the in-degree baseline counts its intra-region and
cross-region predecessors. The topological order classify_chain() builds over that baseline follows
every edge, inside a region and across regions, and leaves the sentinel out. classify_plan() passes
`UnorderedHostWork::InTurnWhenDisjoint`, so two task bodies no path orders chain when they share no
declared byte (`modules/engine/execution/README.md`). capture_base_state()
also builds the node table, so the plan keeps it whichever way it is published.

A commit with the chain off leaves the plan unclassified and empties a chain an earlier commit
classified, and invalidate_plan() does the same, so the chain's order never names a freed node.
chain_unclassified() is true while the chain is allowed and no commit since has classified the
plan; DynamicGraph composes again at its next run when it is.

Every classification replaces the plan's chain record, so it drops the command graphs an earlier
composition recorded, one step and several steps a launch, and release_chain() drops both and the
refusal through `ReplayRecordings::clear()`; the next replayed run records the new plan once
(`docs/design/GRAPH_REPLAY/README.md`, layer 2).

### commit: undo before free

retire_regions() undoes every cross-region edge on a dirty base while all endpoints are still
alive, so freeing torn-down nodes leaves no dangling pointer in any other node's boundary list.

### commit: registration indices

renumber_registration_indices() groups registration indices by value, not by consecutive run, so
one add() call's local index maps to exactly one global index even if its nodes are not contiguous
in st.nodes.

### RegionState: generation and rule_nodes

build_region() stores the recorder generation it built from, which is_current() compares, and the
last node of each rule, from which registration_of() reads the index that the latest commit wrote.
It also gives each node a plan index from a counter that only rises, so the indices of a composed
plan have gaps; nothing in the composed plan indexes a table by them. A commit that classifies the
plan for the chain stamps every node's position over that index ("commit: the chain").

### RegionComposer: moves

The source of a move holds no state: no region, no plan and no sentinel. commit() creates the
state, with its sentinel, when it finds none, so the source composes again. The target takes the
source's chain setting, and the source keeps its own.

### rearm

rearm() re-arms the live in-degree of every node, and of the sentinel, from the two-layer baseline:
the intra in-degree plus the boundary in-degree. It walks every node of every live region, O(total
nodes) per step. The per-step State and late-binding updaters are not its work; the step driver
runs them from the StepMachinery that DynamicGraph::refresh_updaters() gathers.
