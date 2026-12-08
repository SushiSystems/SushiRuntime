# record_blocks

The module holds `RecordBlocks`, a lock-free list of record blocks that is rewound and never freed
while it lives. The dependency tracker and the task graph take their recording entries from it. It
is an internal, header-only module: its header is never installed.

It depends on the C++ standard library and on no other module of the repository.

## Public entry points

| Header | Holds |
| --- | --- |
| `record_blocks.hpp` | `RecordBlocks` |

Every name is declared in `SushiRuntime::Internal`.

## record_blocks.hpp

### RecordBlocks

`RecordBlocks<T>` hands out records from blocks of 64. obtain() claims an index in the current
block with one `fetch_add`. A caller that finds the block full allocates the next one and links it
with a compare-and-swap; the loser of that race frees its block and uses the winner's. rewind()
sets every block's index back to zero and keeps the blocks, so a second fill of the same size
allocates nothing. rewind() requires that no obtain() runs and that no record handed out is read
again.

for_each() visits the records handed out since the last rewind(), in the order they were handed
out, and stops at the first block that is not full. Its cost is the records handed out, not the
blocks held. Like rewind(), it requires that no obtain() runs. The dependency tracker uses it to
clear only the shards its buffers touched.

The design is in [`PLAN_BUILD_COST`](../../../docs/design/PLAN_BUILD_COST/README.md).
