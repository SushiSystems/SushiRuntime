# Memory of the distributed layer

A page of [layered execution](README.md). It says where the bytes of a task are while the task is
away from its master, which thread may touch them, and when. The classes are described in the
READMEs of [`dispatch_executor`](../../../modules/extension/dispatch_executor/README.md),
[`buffer_exchange`](../../../modules/extension/buffer_exchange/README.md) and
[`memory`](../../../modules/platform/memory/README.md).

## The problem

Both ends of the layer reached USM through its address. A worker's reader thread copied each chunk
into managed memory with `memcpy`, and the master's threads read inputs from managed memory and
wrote outputs into it. CUDA on Windows gives managed memory no concurrent access: a host access
while any kernel runs on that GPU ends the process with code `0xC0000006`. SushiAI's cluster test
died with that code inside `WorkerBufferCache::accept_chunk()`, in one process that held both the
master and its worker (B-135). The entry records the place and the code; that a kernel of the master
ran at that moment is inferred from them. Device USM cannot be read by address on a GPU at all, so
`Cluster::share()` refused it.

Eight more faults sat in the same code:

- An input was read from, and an output written to, the lowest device that held an instance of the
  buffer, whatever device the node stood on.
- A chunk that arrived after its task had been taken back could still be written into the buffer.
- A part that reads and writes one operand, such as the `C` of a `gemm` with `beta` other than 0,
  started from unset memory on the worker.
- A whole task that reads and writes one buffer asked for a version its own dispatch had already
  replaced, and was told the version was stale.
- The chunks of such a task went straight into its input, so a task taken back halfway left half
  of a new value for its rerun to read.
- A worker asked for the inputs of a job one after another, which costs one round trip each.
- A task that writes a window of a buffer was sent like any other. The worker returned the whole
  buffer, with unset memory outside the window, over the bytes of the master.
- A late-bound task was sent without the window its step had set, so the worker computed the whole
  width.

## The rule

No thread of the layer touches the bytes of a buffer through its address. They move through the port
`HostAccess` of `memory`. Its USM adapter copies shared and device memory with a queue copy on the
device that owns it, and pinned host memory with `memcpy` on the calling thread. On a CPU device
every kind is host memory, so the calling thread copies it and waits for no queue. The rule holds on
the master and on every worker.

A thread of the layer that waits for an event asks for its status and never blocks inside the device
runtime: the transport, pool and exec threads of a master and its workers may wait at once, and
Intel's OpenCL CPU runtime can
[block such threads for good](../../../modules/foundation/sycl/README.md#wait-and-wait_and_throw).

## On the worker

`WorkerBufferCache` keeps at most one instance of a buffer in each memory space, and a job gets the
instance in the space its kernel works in:

| Registered with | Memory of its views |
| --- | --- |
| `register_kernel()`, `register_part_kernel()` | Device USM on the device the dispatch names |
| `register_host_kernel()` | Pinned host memory, which the host may touch while any kernel runs |

A job holds its instances through `CacheLease`s. While one lives, its memory is neither freed nor
evicted nor written by a pull. The budget has a total and a limit per space: `cache_bytes` is the
total and each device may hold all of it; with 0 each device gives half of its memory, and the total
is their sum. Pinned memory never passes half of the machine's memory. A job that finds no room
beside the batch being gathered runs in the next batch, and fails only when it does not fit alone.

A job asks the master for every input it lacks and then waits for all of them, so the pulls of one
job overlap. A version the cache holds in another space is copied from there and not pulled again.
A chunk is taken only at the offset its pull expects next. A chunk that was lost is therefore found
by the idle timeout of the pull.

What a job wrote becomes the next version in the cache only when a whole task finished and its
master is still connected. A part wrote only some of the bytes, a failed kernel may have written
anything, and a master that is gone names no version, so each of the three leaves nothing behind.

## On the master

`BufferExchange` moves bytes only for a task in flight. `open_task()` runs before the task is sent.
It fixes, for every buffer, the instance the bytes are copied to and from: the one on the device of
the task's node when that device holds one, else the one at the buffer's home. A local kernel follows
the same rule in `KernelPointers::bind()`. A node with no device here, or a buffer with no instance,
keeps the task on this machine.

`finish_task()` and `forget_task()` end the transfers. Both wait for a copy in progress, so after
either has returned no thread of the exchange reads or writes an instance for that task. Retiring a
handle waits the same way in `SharedBuffers::unshare()`.

The task, and not the buffer's version, decides whether bytes may move. Until a task ends, the graph
lets no other node write the bytes it reads or touch the bytes it writes, so a copy made for it is
right at whatever version the buffer has reached. The version may rise while the task is out: a buffer
has one, and a node that writes another window of it raises that one when it ends. Versions name what
a worker has cached and nothing else.

A chunk of the wire is smaller than a copy should be. `BufferExchange` joins the chunks that follow each
other into blocks of 4 MiB of host memory and makes one device copy of each, in both directions. All
blocks together hold at most 256 MiB, and a transfer that finds none left copies chunk by chunk.

A buffer that a task reads and writes is called updated. Its dispatch raises the version from v to
v + 1 before the worker asks for v. The exchange answers that pull, because the buffer still holds
the bytes of v: what the worker sends back is collected in host memory, and `finish_task()` writes
it into the buffer. A task taken back therefore leaves the bytes its rerun reads. The price is host
memory of the size the task writes, for as long as it is out.

That last write can fail halfway, when a device refuses one of its copies. The buffer then holds old
bytes in some runs and new ones in others, and the collected output is gone. `finish_task()` answers
`Torn`, and the run ends with an error that names the node. The buffer's version still rises, because
the worker holds the whole result under the version of the dispatch and the two must not pass for one
another.

A part names the buffers it updates once more as inputs, after all its other inputs. The worker
pulls the old bytes with them, and its part kernel sees each one twice: at the operand's own
position, and past the operands the split binds, where kernels do not look.

## Which tasks leave

A whole task is sent only when the worker's answer can replace the bytes of each output: it writes
every buffer whole, names no output twice, and iterates its full width. A task that writes a window
stays on the master, and so does a late-bound one in a step that set it a window. Work over a part of
a buffer reaches a worker as a part of a split node, whose dispatch names the bytes it writes.

## What a kernel may touch

A queue kernel or a part kernel touches its views only in work it submits to its queue. A host kernel
touches them on the thread that calls it. On the master, a task's local fallback is handed the
master's own buffers, so a buffer that a host kernel touches there is allocated with
`Residency::Host`.

`Cluster::share()` takes buffers of `Shared`, `Device` and `Host` residency. It refuses `Planned`,
since the runtime may evict or move that memory while a chunk is being copied.

## Decisions

The owner delegated the choice of methods in this layer to the engineer and may overturn any row.

| Id | Decision | Set aside |
| --- | --- | --- |
| M1 | One port, `HostAccess`, for every host copy of a buffer's bytes | A device copy written into the cache and one written into the exchange |
| M2 | A worker keeps device memory for queue kernels and pinned memory for host kernels | Pinned memory for every view, which each kernel would read over the bus; managed memory with chunks copied on the device, which a host kernel could still touch during a run |
| M3 | The bytes of a chunk are copied while the cache's mutex is held | Copying outside it, where eviction would find the buffer in use and refuse a job that fits |
| M4 | An open pull outlives the lease that asked for it and can be evicted | Ending it with the lease, which throws away the chunks a job of the next batch needs |
| M5 | An instance per task, chosen when the task is sent | An instance per buffer kept in `SharedBuffers`; one looked up at each chunk, which could change under a stream; an observer of every dropped instance |
| M6 | An updated buffer is collected on the host until its task ends | Writing it in place, which leaves half a value for a rerun; a second device buffer, which costs the scarcer memory |
| M7 | A part names its updated operands as its last inputs | A flag in `PartOutput`, which needs a new protocol version; keeping such parts on the master |
| M8 | A buffer belongs to the device it was made on, and a copy a plan adds elsewhere does not move it | The lowest device that holds an instance, which moved a node after its first run |
| M9 | A node that a placement rule matched is never cut | Cutting it, which sent parts to devices the rule had not named |
| M10 | Parts of one node share a batch of a worker, though each reads the operand the others write | A batch for each part, which leaves a worker's second device idle |
| M11 | An update a device refuses halfway ends the run with an error | Running the task again on what is left, which computes a wrong result and reports none; copying the old bytes aside first, which doubles the memory of every update for a fault of a lost device |
| M12 | A copy is made for a task in flight at whatever version the buffer is | A check of the version at each copy, which ended the pull of a task whenever a node that writes another window of the buffer had finished, and sent the task again |
| M13 | A task that writes a window, or whose step set its window, runs on the master | Sending the window, which needs a new protocol version and a worker kernel that takes one |
| M14 | The master joins chunks into device copies of 4 MiB, from a bounded amount of host memory | A copy for each chunk, with which 64 MiB of managed memory took 1031 ms to a worker and back over TCP on Windows, against 403 ms (`Benchmark_DistributedOffload`); longer frames, which hold up the control frames of their connection; an unbounded block for each stream, which grows with the workers |

## Limits

- A part pulls each operand whole, although it reads only its own ranges.
- An output whose runs are short costs one frame and one device copy for each run.
- A pull copies the whole buffer, so it may read a window another node is writing at that moment. The
  task that asked does not read those bytes.
- That a queue copy from managed memory is safe on Windows with CUDA while another kernel runs is not
  measured. SushiAI's `Medium_ClusterRun`, repeated on that machine, settles it.
