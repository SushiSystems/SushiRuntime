# Phase 2: Vulkan interop, the missing half

Phase 2a is the `interop` module, paired with SushiEngine's
`docs/design/EXECUTION/INTEROP_AND_HANDOFF.md` (which governs engine-side bridge rules) and
`docs/design/CONTINUUM/README.md` (the one simulation consumer these rules are designed for; the
engine's legacy matter ring uses the interop until it is removed). Phase 2b is unbuilt.

## Problem

Without this phase, every GPU result reaches the renderer through a host round-trip (solver → `read_range` →
mirror → ECS → extract → Vulkan upload). Phase 2a removed the host copy for single buffers, but
two bottlenecks remain at the Vulkan–SYCL boundary:

1. **Per-slot dedicated imports force per-tick graph invalidation.** A ring consumer that exports
   3 to 5 separate dedicated `VkDeviceMemory` allocations rotates raw device pointers every tick.
   Because compiled graphs and Layer 2 `command_graph` recordings capture buffer base addresses,
   pointer rotation forces callers to rebuild and recompile device graphs on every tick and consumes
   one OS handle and dedicated WDDM memory allocation per ring slot.
2. **Host-blocking completion drains the GPU and triggers WDDM contention.** Today
   `CompletionToken` has no GPU-timeline signal (`IExecutionEngine::execute` returns no exportable
   semaphore, and `ChainRun::finish` / `ChainReplay::finish` block on `queue_.wait_and_throw()`).
   On a single GPU sharing CUDA (SYCL) and Vulkan, blocking the host thread between simulation and
   rendering stalls both pipelines and incurs multi-millisecond context-switch waits behind graphics
   work (measured at 3.6 ms in `chain.wait` on the target RTX 3080 Ti in SushiEngine's trace).

## Phase 2a: External memory import (built; single-slab ring extension)

- **Public surface (`modules/surface/interop` and `modules/surface/api/include/SushiRuntime/api/interop/interop.hpp`):**
  `Runtime::import_device<T>(const ExternalMemoryDescriptor&)` imports an exported Vulkan device
  allocation (Win32 NT handle or POSIX opaque FD, allocation byte size, device UUID matched against
  `InteropCapabilities::device_uuid`, and explicit `ExternalHandleKind`) and returns an ordinary
  `Buffer<T>` over a borrowed `Allocation`.
- **Implementation seam:** intel-llvm/DPC++ via `sycl_ext_oneapi_bindless_images`
  (`import_external_memory`, `map_external_linear_memory`, capability-probed through
  `sycl::aspect::ext_oneapi_external_memory_import` and `supports_importing_handle_type`).
  `ExternalHandleKind::Unspecified` is rejected at translation; handle ownership follows one rule
  (Win32: exporter closes; POSIX: driver owns FD on successful import).
- **Single-slab ring support (additive, zero API break):** A ring consumer (such as SushiEngine's
  `CONTINUUM` deformed-mesh/crack/field `SharedField` ring) allocates **one** exportable
  `VkDeviceMemory` + `VkBuffer` sized `K_SLOTS * aligned_slot_stride` and imports it once via
  `import_device<T>()`, yielding one stable `Buffer<T>` base pointer. Simulation kernels address
  slot `s` as `base + s * stride` (reading `s` from the device parameter slab in
  [GRAPH_REPLAY/DAG_REPLAY_AND_BATCHING.md](../GRAPH_REPLAY/DAG_REPLAY_AND_BATCHING.md)), while
  dependency tracking continues to track byte sub-intervals (`BufferRegion`) over the single
  allocation and Vulkan tracks per-slot `(VkBuffer, offset, size)` sub-range barriers rather than
  whole-buffer barriers. One OS handle, one WDDM allocation, and zero graph pointer invalidations
  on ring rotation.

## Phase 2b: External timeline semaphore sync (the overlap half)

Phase 2b replaces host-blocking `wait()` at the SYCL–Vulkan boundary with GPU-timeline
synchronization over an exported Vulkan timeline semaphore (`VK_SEMAPHORE_TYPE_TIMELINE`).

### Capability probe and ownership

- Extend `InteropCapabilities` (`modules/surface/interop/include/SushiRuntime/interop/interop_capabilities.hpp`)
  with `semaphore_import` and `importable_semaphore_kinds`, probed via
  `sycl::aspect::ext_oneapi_external_semaphore_import` and
  `supports_importing_handle_type` for `timeline_win32_nt_handle` (Win32) and `timeline_fd`
  (POSIX).
- Add `ExternalSemaphoreDescriptor` (OS handle, explicit `ExternalSemaphoreHandleKind`, device UUID
  matching the paired SYCL device) and an RAII `ExternalSemaphore` handle returned by
  `Runtime::import_semaphore(const ExternalSemaphoreDescriptor&)`.
- Borrowed ownership and handle closing mirror Phase 2a exactly (Win32: exporter owns and closes
  the NT handle after import; POSIX: driver takes ownership of the FD on success). Zero SYCL types
  leak into public headers.

### Submission attachment on Chain, Replay, and `RunBatch`

- Define a plain value struct `ExternalSemaphoreOp { ExternalSemaphore* semaphore; std::uint64_t value; }`
  and allow callers to attach optional wait operations (`wait_before`) and signal operations
  (`signal_after`) to an asynchronous `Graph`, `DynamicGraph`, or `RunBatch` submission.
- On submission onto the device's in-order execution queue:
  1. Enqueue `queue.submit([&](sycl::handler& h) { h.ext_oneapi_wait_external_semaphore(sem, wait_val); })`
     before the step or batch runs when recycling a ring slot whose prior Vulkan render pass may
     still be in flight (preventing write-after-read without a host wait).
  2. Submit the `ChainRun`, explicit-DAG `ChainReplay` (`ext_oneapi_graph`), or chained/replayed
     `RunBatch` onto that same queue.
  3. Enqueue `queue.submit([&](sycl::handler& h) { h.ext_oneapi_signal_external_semaphore(sem, signal_val); })`
     after the final publish step so Vulkan's `vkQueueSubmit2` waits on `signal_val` at
     `VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT` directly on the GPU timeline.
- When `semaphore_import` is false (or on a toolchain without the extension), `import_semaphore`
  returns `ErrorCode::Unsupported` at setup time so the consumer falls back cleanly to the Phase 2a
  host-fence path with no silent mid-run failure.

### Eliminating end-of-tick host readback stalls (paired with Phase 7 `add_download`)

GPU-timeline semaphore handoff only achieves sim/render overlap if the host does not block on a
synchronous `Buffer::read_range()` at the end of the tick for telemetry or invariant summaries.
Consumers pair Phase 2b with Phase 7's graph-resident `add_download` ([BB_6_DATA_PLANE.md](BB_6_DATA_PLANE.md)):
the final node of tick `T` copies compact diagnostic summaries (energy/mass/momentum invariants,
peak stress/Mach, active tile counts) into a ring-buffered pinned host staging slot, and the host
reads slot `(T - 1) % D` on the next tick without stalling before Vulkan `vkQueueSubmit2`.

### Non-goals

- Importing Vulkan images: the boundary transfers buffers only (P4).
- Recording semaphore wait/signal nodes inside a `command_graph`: timeline values advance every
  tick, so wait and signal commands are submitted immediately before and after `ext_oneapi_graph`
  on the same in-order queue rather than baked into the finalized graph.

## Proof obligations

1. **Windows & Linux timeline spike (`EXECUTION` phase 38):** Vulkan exports a timeline semaphore,
   SushiRuntime imports it via `sycl_ext_oneapi_bindless_images`, SYCL signals value `N`, Vulkan
   waits on `N` and signals `N + 1`, and SYCL waits on `N + 1` before overwriting the slot: zero
   host waits between them and clean under Vulkan synchronization validation.
2. **Overlap verification:** With 3 frames in flight on a single RTX 3080 Ti, an Nsight Systems
   capture shows simulation tick `T + 1` executing on the GPU while Vulkan renders tick `T`, with
   zero host `cuStreamSynchronize` / `chain.wait` on the steady-state render-handoff path.
