# Phase 7: Data-plane maturation

The call-site survey's category B: things the engine built that the runtime should own. Ordered
by leverage.

1. **Batched transfer and 1-tick pipelined async D2H readback.** `read_range`/`write_range`
   perform one synchronous `memcpy(...).wait()` each, forcing host stalls at tick boundaries even
   when Phase 2b timeline semaphores handle Vulkan handoff. Add
   `Buffer::write_ranges(span<const RangeWrite>)` / `read_ranges(...)` (one submit, many
   ranges, one wait) and graph-resident `add_upload`/`add_download` nodes so boundary transfers
   live *inside* the composition and overlap with compute. In SushiEngine, `add_download` copies
   compact `CONTINUUM` and ECS tick diagnostics into a ring-buffered pinned host staging slot that
   the host reads 1 tick later (`T - 1`), removing the end-of-tick host stall ahead of Vulkan
   submission. Dirty tracking remains domain knowledge on the engine side.
2. **Growable buffers, honestly scoped.** In-place resize is impossible by construction (nodes
   capture raw pointers) and the fail-fast overflow contract is *correct*: keep both. What the
   runtime can give is the blessed reallocation path the animation evaluator hand-rolls today
   (reallocate → rebuild → recompile on every `bind_clip`): `Buffer::rebind(new_count)`
   returning a fresh allocation plus a graph-side invalidation that turns the next `run()` into
   a rebuild instead of a use-after-free. One primitive, two current call sites (animation clips,
   any future streaming table), and the failure mode changes from "silent stale pointer" to
   "explicit recompile".
3. **Report-free and reusable runs**: folded into phase 3 (the `run(RunReport&)` overloads); listed
   here because it is data-plane hygiene as much as RT hygiene.
4. **The pool decision: done, by deletion.** The choice was
   between routing the fluent handles through the allocator and demoting the pool. Measurement
   settled it (the record is in the evidence): instrumenting every USM entry point showed allocation happens once per
   `Buffer`/`State` the caller constructs, at setup, and never during a run; 1000 steps, a
   reduction, and 32 regions streaming in and out all allocate nothing. Pooling amortises
   high-frequency small allocation and there is none, and the pool's 4 KB ceiling sat below the
   buffers the runtime actually allocates, so routing through it was never viable. Deleted rather
   than demoted, since demoting hides dead code instead of removing it. `Memory::USMRegistry` now
   owns pointer ownership, which is the part that had a real invariant. Design in
   the usm allocation seam design spec in the version history.
5. **Deterministic device sort.** Spatial hashing, `CONTINUUM` cell-linked particle sorting, and
   alpha-sorted particle rendering require deterministic key-value sorting on the device with
   layout-only tie ordering. The fixed-order radix/counting sort primitive lives in SushiBLAS
   (paired with `GRAPH_REPLAY` phase 10 device-sized replayability) rather than being hand-built
   in each engine domain.
6. **`State<T>`: adopt or demote.** Zero engine references: both ECS chunk buffers and `CONTINUUM`
   single-slab ring buffers address slots explicitly through device-slab indices. Demote
   `State<T>` from the front page of the API to a convenience wrapper before the v1.0.0 freeze.
   An API frozen at v1 should not lead with a type its real consumers never use.
