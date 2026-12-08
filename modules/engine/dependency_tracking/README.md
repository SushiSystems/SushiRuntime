# dependency_tracking

The module holds the tracker that turns the reads and writes of the nodes added to a graph
into edges: read after write, write after read and write after write, per byte range of each
allocation. It is an internal module: its headers reach the modules that name it and the tests, and
are never installed. Its names are in `SushiRuntime::Internal::Graph`.

It depends on `core`, `task`, `region` and `record_blocks`.

## Public entry points

| Header | Holds |
| --- | --- |
| `dependency_tracker.hpp` | `DependencyTracker`, `DependencyTracker::NodePlacement`, `BufferHistory`, `ResourceState`, `EdgeLock` |
| `access_index.hpp` | `AccessNode`, `AccessIndex` |

## dependency_tracker.hpp

### shard_of

shard_of() shards on the buffer's `GlobalHandle` (the region's base), not the sub-region, so
every access to one buffer lands in the same shard. It takes the handle's own `std::hash`, a
SplitMix64 mix of its two words, so the shard does not depend on an address. It is public because
the tests use it to find two buffers that share a shard, and nothing else calls it.

### BufferHistory and ResourceState

A shard holds a lock-free list of `BufferHistory` records, one per buffer that hashes to it. A
record keeps two `AccessIndex` trees, one of writes and one of reads, the next sequence number, the
highest node position among its entries and a `busy` flag that resolve() holds while it reads and
changes the record.

Two threads that add the same buffer at once race on the shard's compare-and-swap. The loser scans
the records that won and takes the existing one; its own record stays unused until reset().

### DependencyTracker

The constructor builds an empty tracker.

### resolve_node, NodePlacement and resolve

resolve_node() resolves all the tracked regions of one node, reads then writes, and returns how many
named no base. It opens a `NodePlacement` first: the placement counts the node in flight, then
draws its position from one counter shared by every node of the tracker. Every access of the node
resolves at that position. `TaskGraph` calls resolve_node() once per added node.

resolve() is a node of one access. It draws the position under the buffer's `busy` flag, so for a
single access the position order and the arrival order of the buffer agree. Tests call it directly,
and use `NodePlacement` to deliver the accesses of two placed nodes in an order of their choosing.

### access_count, block_count and visit_count

access_count() is the number of accesses resolved since the last reset(). block_count() is the
number of record blocks the tracker has allocated over its life, `AccessNode` and `BufferHistory`
lists together; it starts at two. visit_count() is the number of index nodes resolve() examined
since the last reset(), counted in both passes. Tests read all three.

### ~DependencyTracker

The destructor frees the record blocks. Nothing else is held, so a graph destroyed without
compiling leaks nothing.

## access_index.hpp

### AccessIndex

`AccessIndex` is a treap of `AccessNode` records keyed by start offset. Each node keeps its end,
saturated at the largest `std::size_t` for `K_WHOLE` or an overflow, and the largest end in its
subtree. The heap priority is a SplitMix64 mix of the access's sequence number, so the tree's shape
does not depend on the order of offsets and its expected depth is logarithmic.

visit_overlapping() descends from the root and skips a subtree whose largest end is at or before
the region's start, and the right subtree of a node that starts at or after the region's end. It
visits every access whose interval meets the region, and possibly some that only touch it; the
caller filters with `BufferRegion::overlaps()`. Its cost is O((k + 1) log n) for k overlapping
accesses among n. insert() is O(log n) expected. clear() drops the root; the records belong to the
tracker's `RecordBlocks` and are rewound by reset().

## dependency_tracker.cpp

### resolve_at

Each access raises the access count, finds the buffer's history in its shard and takes the
history's `busy` flag. Under it, the access receives the next sequence number of its buffer, which
keys the treap, and carries its node's position, which orders it. Then:

1. A pass over the writes index finds the cover: among the writes placed no later than the node,
   the newest that overlaps and contains the region.
2. A second pass over the writes index, and for a write a pass over the reads index, visits every
   overlapping access of another node. One placed earlier and not older than the cover becomes a
   predecessor of the node. One placed later becomes its successor: that node reached the buffer
   first, so the edge is added to a node already recorded, before compile().
3. A write of the whole buffer (offset 0, length `K_WHOLE`) empties both indices when no entry is
   placed after it and its node is the only one in flight. The access is then inserted into the
   index of its kind.

A write is ordered against every overlapping access of another node, read or write; a read against
every overlapping write, and readers stay parallel. A node is never ordered after itself.

#### Order of nodes

Every node holds one position before any of its accesses resolves, and every edge resolve_at() adds
runs from the lower position to the higher. Edges only go up a total order, so no cycle can form,
whatever order the threads take the buffers' flags in. Every conflicting pair of accesses a < b is
joined by a path. If b arrives second, it links a directly or, when a is older than b's cover c,
through c, which conflicts with a and is joined to it by the same argument on a shorter span. If a
arrives second it links b directly, because b is still in the index: an index is emptied only when
its whole write's node is alone in flight and no entry is placed after it, so every node placed
before that write has finished. `NodePlacement` counts the node in flight before it draws, both
sequentially consistent, so a node that draws a lower position is seen in flight or finished.

Recorded from one thread, the positions follow the calls, no entry is ever placed later, the one
node is the only one in flight, and every result is the one the arrival order gave.

#### Equivalence with the chain walk

The chain walk this replaces went from the newest access back, ordered the node after each
overlapping access (writes only, for a read), and stopped at the first write that contained the
region; the predecessors were therefore exactly the overlapping accesses whose sequence is at least
that of the newest containing write. The index finds that newest containing write among the
overlapping writes, since containing implies overlapping, and keeps exactly the overlapping
accesses at or after it, so the set is the same. Emptying both indices at a whole-buffer write
drops nothing reachable, because that write contains every region of the buffer and so bounds every
later lookup that overlaps anything. A region of a zero length overlaps nothing and receives no
edge in either. The equivalence holds for regions whose end fits in a `std::size_t`;
`RandomSequencesMatchTheChainWalk` compares the two over 2000 seeded sequences.

Entries are never trimmed. An access covered by the union of later partial writes is still a
predecessor of a region none of those writes contains, so trimming would drop an edge the chain
walk gave.

#### Cost per access

| Recording | Index nodes examined per access |
| --- | --- |
| N disjoint tiles of one buffer | O(log N) expected; no access overlaps, so both passes prune to a path |
| Repeated whole-buffer access, one thread | O(1) per write after the first, and O(r) for a write after r whole reads; each whole write empties the indices |
| Random overlapping partial writes | O((k + 1) log n), where k counts every overlapping access since the last whole write, including those older than the cover |

The chain walk examined every access since the cover, so N tiles cost N (N - 1) / 2. In the third
row the index can examine overlapping accesses older than the cover that the chain walk never
reached; it never examines an access that does not overlap the region, beyond the pruned path.

#### Concurrency

`TaskGraph` promises that add_node(), add_task() and add_native() may run from several threads at
once (`modules/engine/graph/README.md`, "Lock-free construction"), and each of them calls
resolve_node(). The tree is not lock-free, so each `BufferHistory` has a spin flag: a test-and-set
that yields while held. One thread recording a buffer takes it uncontended, at one atomic exchange
and one release store per access. Two threads that record different buffers never share a flag.
Positions, not the order the flags are taken in, decide the direction of each edge.

Two costs come with concurrent recording and none with one thread. A node placed early that
reaches a buffer late adds an edge to every later overlapping access it finds, some of which a
path through a later write already orders. A whole-buffer write empties nothing while another node
is in flight, so the index of a buffer written whole again and again grows until a whole write
finds itself alone; each lookup then examines the overlapping entries since that point.

### reset

`reset()` returns at once when no access was resolved since the last reset. Otherwise it visits the
`BufferHistory` records handed out since the last reset, with `RecordBlocks::for_each()`, clears the
shard of each, and rewinds both record lists. Its cost is the buffers touched, not the 1024 shards.
A record that lost a race to add its buffer also names a base, so clearing its shard is harmless.

It needs no epoch retirement because it runs only after recording has finished: `TaskGraph` calls
it from compile() and take_nodes(), which `modules/engine/graph/README.md` forbids running beside
add_node() and add_task(), and from the tracker's owner on destruction.

### add_dependency

`add_dependency()` takes the `EdgeLock` of the source node's group, one of 64 picked from its
address, then checks the inline successor list and the spillover list for the edge before adding
it, so an edge is recorded once and the target's in-degree raised once. `Node::add_successor()`
requires one caller per node at a time; under concurrent recording two threads can add an edge
from the same node, the second through a node placed late, and without the lock they write the same
inline slot and lose one edge whose in-degree was still counted. The lock is innermost: nothing is
taken while it is held.
