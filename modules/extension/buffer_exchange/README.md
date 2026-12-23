# buffer_exchange

The module moves buffer bytes between a master and its workers. `SharedBuffers` gives each shared
buffer a version and copies its bytes; `BufferExchange` answers the pulls of a worker in chunks and
writes the chunks of a task's outputs. It is an internal module: its headers reach the modules that
name it and the tests, and are never installed. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

It depends on `core`, `handle`, `log`, `machine`, `transport` and `wire`, and its sources on `memory`
and `task`. From `machine` it uses `ByteRuns` (`machine/byte_runs.hpp`), the bytes of an output a
task writes; from `memory` the port `HostAccess`, which makes every copy. Its log records are under
`K_BUFFER_EXCHANGE_LOG_CATEGORY`. Why the module is shaped this way is on
[a page of the design](../../../docs/design/LAYERED_EXECUTION/DISTRIBUTED_MEMORY.md).

## Public entry points

| Header | Holds |
| --- | --- |
| `shared_buffers.hpp` | `SharedBuffers`, `BufferAccessStatus` |
| `buffer_exchange.hpp` | `BufferExchange`, `BufferExchangeStatistics` |
| `copy_block_limits.hpp` | `CopyBlockLimits`, how much one copy moves and what the copies may hold |
| `chunk_status.hpp` | `ChunkStatus`, what became of one chunk of an output |
| `task_end.hpp` | `TaskEnd`, what a task that ended left in the buffers |
| `task_transfers.hpp` | `TaskTransfers`, `TaskOutput`, `whole_buffer()` |
| `buffer_exchange_log_category.hpp` | `K_BUFFER_EXCHANGE_LOG_CATEGORY` |

## shared_buffers.hpp

A buffer is a `GlobalHandle`, and the wire carries the handle itself. `SharedBuffers` keeps no
address: a copy names a device, and the set asks the `HandleHomeReader` where that device's instance
is. `instance_device(handle, device)` says which device a node on `device` works on: that one when it
holds an instance, else the buffer's home. `KernelPointers::bind()` picks the memory of a local kernel
the same way.

`read()` and `write()` ask for no version. A copy is made for a task in flight, and until that task
ends no other node writes the bytes it reads or touches the bytes it writes: the graph orders them.
The version may still rise meanwhile, when a node that writes another window of the buffer ends. Both
calls run without the set's lock, so a long copy holds up no other buffer. `unshare()` takes the
buffer out of the set and then waits for the copies of it that are in progress; after it returns the
memory may be freed.

| Status | When |
| --- | --- |
| `Ok` | The bytes were copied |
| `Gone` | The handle is not shared, or has no instance on the device named |
| `OutOfRange` | The bytes pass the buffer's end |
| `Failed` | The device refused the copy; one `WARN` names the buffer, the device and the bytes |

## buffer_exchange.hpp

Bytes move only for a task in flight. `open_task(id, transfers)` names the worker, the device of the
task's node on this machine, the buffers the worker may pull and, for each output, the runs of bytes
it sends back. The exchange fixes the instance of every buffer there, and refuses the task when one
has no instance on a device. Two calls end the transfers, and both wait for a copy in progress:

- `finish_task(id)` when the worker reported success. It answers with a `TaskEnd`: `Whole` when every
  output is in its buffer, `Incomplete` when one is not and the task may run again, `Torn` when a
  buffer the task also reads holds only part of its output.
- `forget_task(id)` when the task was taken back.

`serve_pull(worker, id, version)` returns the `FrameSource` that answers one `BUFFER_REQUEST`. Each
frame goes out for a task of that worker that was sent to read this version. When that task ends in the
middle, another one that reads it takes over. With none left, or when the device refuses a copy, the
stream ends with `BUFFER_ABORT`, reason `Gone`.

`apply_output_chunk(from, chunk, last)` takes the next bytes of the output's runs, in run order. The
first bytes of the first run are always taken and start the output over.

| `ChunkStatus` | What the exchange did |
| --- | --- |
| `Applied`, `Completed` | Took the bytes; with `Completed` the output is whole |
| `Gap` | Nothing: the bytes lie in a run but are not the next ones. The output starts over |
| `Failed` | Lost the bytes: the device refused the write, or no host memory was left. The output starts over |
| `Stale` | Nothing: the chunk names another version than its task writes |
| `Gone` | Nothing: the buffer is not shared any more |
| `Malformed` | Nothing: wrong purpose, buffer, size or last-chunk flag, or bytes outside the runs |
| `Unexpected` | Nothing: no task with this id is in flight on this connection |

### Copies and chunks

A chunk is 256 KiB unless the cluster says otherwise, and a device copy has a price of its own beside
its bytes: 64 MiB of managed memory left a GPU under Windows in about 1000 ms in copies of 256 KiB and
in 350 ms in copies of 4 MiB. The exchange therefore joins the chunks that follow each other in a
buffer into a block of host memory and copies the block. A pull fills its block and sends it chunk by
chunk; an output fills one with the chunks that arrive and writes it when it is full or its run ends.
The answer `Completed` comes after the last of these writes. A device that refuses a block costs the
output all chunks in it, and the chunk that found the block full reports it.

`CopyBlockLimits` bounds the memory: 4 MiB a block and 256 MiB for all of them. A transfer that finds
none left copies chunk by chunk until some is given back, and so does one whose bytes fit in one chunk.

### A buffer the task also reads

The bytes of such an output are held in host memory and written into the buffer by `finish_task()`,
so a task that is taken back leaves the bytes its next run reads. Until then the exchange holds as
many bytes as the task writes of that buffer. The worker may pull the version the task reads although
the dispatch has raised the buffer to the next one, since the bytes are still those of the version
read.

`finish_task()` writes the held bytes run by run. If the device refuses one of these copies, the runs
written before it stay written and the call answers `Torn`. The task's input is then gone, so its
owner ends the run instead of running it again.

### Locks

Each task in flight has a `TaskRoute` in `source/`, with a mutex that is held across one copy; that is
what ending a task waits on. The table of routes and `SharedBuffers` have a mutex each, and neither
is held during a copy. They are taken in the order table, route, `SharedBuffers`.
