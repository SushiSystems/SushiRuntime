# dependency_tracking tests

The tests of the `dependency_tracking` module, mirroring `modules/engine/dependency_tracking/`.
`tests/engine/dependency_tracking/CMakeLists.txt` builds them into `sr_dependency_tracking_test_objects`, linked into `sr_engine_tests`.
`sr test` runs them with the rest; `sr run sr_engine_tests --
--gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_dependency_tracker.cpp

The file covers hazard resolution in `DependencyTracker`. It pins the edge semantics
on raw nodes: read-after-write, write-after-read (`WarCreatesEdge`) and write-after-write
(`WawCreatesEdge`) each add an edge, two readers stay parallel, a shared buffer produces one edge and not several, and a node never depends on
itself. The observable is `in_degree`, the count of incoming edges that the scheduler decrements.

`ResetOfEmptyTrackerKeepsItEmpty` and `ResetOfFilledTrackerForgetsHistory` pin reset(): an empty
tracker stays empty, and a filled one orders the next accesses as a new tracker would.
`SecondFillAfterResetAllocatesNoBlock` reads `block_count()` after two fills of 200 accesses.
`BuffersSharingAShardKeepTheirOwnPredecessors` finds a second buffer in the first one's shard with
`shard_of()` and checks in-degrees derived by hand for whole and partial accesses of both.
`ResetLeavesNoStaleHistoryInAnyShard` resets a tracker that wrote one buffer, lets a buffer of
another shard take the reused record, and checks that neither buffer sees the other's history.

`RandomSequencesMatchTheChainWalk` is the property test of the interval index. `chain_walk_edges()` is the walk the tracker used before the index, kept as the reference.
2000 seeded sequences of 24 whole, tail, empty and partial reads and writes on two buffers of one
shard, with one access in five reusing the node before it, must give the same set of edges.
`DisjointTilesExamineLogarithmicallyManyEntries` writes 1024 shuffled disjoint tiles and checks
there is no edge and `visit_count()` stays under 8 * 1024 * 10, against 523776 for the walk.

Two tests are medium. In `ConcurrentWholeWritesFormOneChain` eight threads resolve 500 whole-buffer
writes each, and the in-degrees must sum to one less than the writes. In
`ConcurrentTilesStayParallelAndAWholeReadWaitsForAll` eight threads write 500 distinct tiles each;
no tile waits on another, and a whole read afterwards waits on all 4000.

`InterleavedNodesOnTwoBuffersFormNoCycle` places A then B with `NodePlacement` and resolves A's read
of x, B's read of y, A's write of y and B's write of x in that order, the order two recording
threads can deliver them; B must wait on A once and A on nothing. Resolving each access on its own
gave B to A on y and A to B on x, a cycle. `EarlierPlacedNodeArrivingLateBecomesThePredecessor`
resolves a read placed second before the write placed first and checks the read waits on the write.
`ReadInsideAWriteWhoseEndOverflowsDependsOnIt` writes from 16 with length `K_WHOLE - 8` and reads
`[20, 24)`; the read must wait on the write.

`ConcurrentEdgesFromOneNodeAreEachRecordedOnce` is medium: eight threads add 500 edges each from one
node, and one shared edge 4000 times. Every edge must be linked once, the shared target's in-degree
must be 1, and none may be lost to two threads writing the same inline slot.

## test_access_index.cpp

The file covers `AccessIndex` on records the test owns: a query returns every access whose region
overlaps, a tail access with `K_WHOLE` length included, `end_of()` saturates `K_WHOLE`, and clear()
leaves an index that finds nothing.
