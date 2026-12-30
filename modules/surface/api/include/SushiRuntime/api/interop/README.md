# api/interop

The Buffer-typed side of memory pairing with another API: the Interop facade and HostExport.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

The vocabulary the facade speaks (ExternalMemoryDescriptor, InteropCapabilities, DeviceUUID) is in
the `interop` module, and the exported functions it forwards to are in `memory_exchange`. Neither
knows Buffer. This folder depends on them, never the reverse.

## interop.hpp

### Interop

Runtime::interop() returns the facade by value and is the only way to get one: the constructor is
private and Runtime is its friend, so a facade never holds a null context. It holds a shared_ptr to
the RuntimeContext, and so
does every Buffer it returns, so the context stays alive until the last of them is destroyed.

capabilities() is the question to ask before either call below. host_export is true when the device
offers host USM (sycl::aspect::usm_host_allocations). device_import is true only when the toolchain imports external memory, the
device is a GPU, it reports the external-memory-import aspect and it reports a UUID. device_uuid is
empty when the device does not report one.

### export_host

export_host allocates host USM on the given device's queue and returns it as a Host Buffer, so a
late-bound count or control accepts it. The
alignment is raised to at least alignof(std::max_align_t) and must be a power of two; the byte size
is rounded up to a multiple of it, and HostExport::bytes holds the rounded size. A count of zero
returns an empty Buffer and zero bytes without allocating. An alignment that is not
a power of two, or a size that overflows when rounded, is a rule the caller broke and stops the
process through `SR_VERIFY`. A failed allocation comes back as an `AllocationFailed` error in the
`Result<HostExport<T>>` the call returns, whether the device returned no memory or the host could
not allocate the Buffer's liveness token; the block is released in the second case.

### import_device

import_device maps memory another API exported and returns it as a Device Buffer: a kernel may use
it, the host may not index it. The buffer's handle records the instance in the residency directory as
`USMKind::Device`, so a task that touches the Buffer is routed to the importing device like any other.

The call returns `Result<Buffer<T>>`. The error is `AllocationFailed` when the host cannot
allocate the Buffer's liveness token, `Unsupported` when the device cannot import (see
capabilities()), and `InvalidAccess` when the descriptor's kind is Unspecified (the default) or
belongs to another platform, when an OpaqueWin32 handle is null or an OpaqueFd handle is above
INT_MAX, when its region ends past allocation_bytes, when the device's UUID differs from
ExternalMemoryDescriptor::device, or when SYCL refuses the handle. A failure part-way through
releases whatever steps had completed. capabilities() returns `Result<InteropCapabilities>`, with
`DeviceLost` for a device that does not answer the query.

A count of zero with a descriptor that passes those checks returns an empty Buffer and imports
nothing.

SushiRuntime never closes or duplicates ExternalMemoryDescriptor::handle; the caller keeps
ownership of it. `modules/surface/interop/README.md` lists each point of the call and what is not
established about the SYCL backend.

Destroying the Buffer retires its handle's directory entry, unmaps the region and releases the
SYCL import handle, in that order. A step that fails is logged at ERROR and the later steps still
run. It makes no other call, so freeing the allocation stays with the API that exported it.

### borrow

borrow() wraps memory the caller owns as a Buffer a graph tracks, and takes no ownership of it.
The caller passes the address, the element count, the device the buffer reports, the residency it
claims and a `LivenessToken` that lives exactly as long as the memory stays valid. The Buffer keeps
an observer of that token and no share of it; the data README's "Borrowed Buffer" section says
what a run then checks. The Buffer's `Detail::Allocation` has no owner, so destroying the Buffer
releases nothing.

The call returns `Result<Buffer<T>>`. For a count above 0 it asks the runtime's memory source for
the kind of the address on the stated device (`USMAllocator::kind_of()`, see
`modules/platform/memory/README.md`): on a device runtime that is `sycl::get_pointer_type` in the
device's context, on a host runtime the source's record of its own allocations. Host USM is
`Residency::Host`, shared USM is `Residency::Shared` and device USM is `Residency::Device`; a stated
residency that differs is refused with `InvalidArgument`, and the message names both. Memory the
source does not know, such as a `std::vector` or memory of another context, keeps the stated
residency unchecked.

A null token, a null address for a count above 0 and a device index the runtime does not drive
are rules the caller broke, and stop the process through `SR_VERIFY`. The memory must be reachable
by every node that names the buffer: host memory for host tasks, USM of the stated residency in the
context of the stated device for device kernels. That context is the runtime's own, so such USM is
allocated with the queue `AdvancedControls::queue()` returns; memory of a `sycl::queue` the caller
made, or of another runtime, is in another context. The runtime's allocator does not record it, so a
task over it runs where its placement says, through `Recorder::task(access, body, placement)` or
an untracked verb's `On`.

A count of 0 returns an empty Buffer.

## host_export.hpp

### HostExport

buffer owns the allocation, and address() returns buffer.data(), so the address has one source.
bytes is the rounded size taken at export time, which the Buffer does not hold. The address
dangles once the Buffer that owns the allocation is destroyed, so that Buffer must outlive every
import the other API made from it.
