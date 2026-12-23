# dispatch_executor

The module holds the worker's job queue and the thread that runs the kernels a master dispatches,
with the bricks that thread is built from. It is an internal module: its headers reach the modules
that name it and the tests, and are never installed. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

It depends on `core`, `handle`, `log`, `api`, `region`, `machine`, `transport`, `wire` and
`worker_types`, and its sources on `coherence`, `frame_transport`, `memory` and `task`. Where a task's
bytes are on a worker, and why, is on
[a page of the design](../../../docs/design/LAYERED_EXECUTION/DISTRIBUTED_MEMORY.md).

## Public entry points

| Header | Holds |
| --- | --- |
| `dispatch_plan.hpp` | `admit_dispatch()`, `judge_job()`, `reads_a_written_buffer()`, `usable_chunk_bytes()`, `EnqueueStatus`, `JobVerdict` |
| `dispatch_executor.hpp` | `DispatchExecutor`, `DispatchExecutorOptions` |
| `dispatch_job.hpp` | `DispatchJob`, `PinnedOperands`, `OutputCopy`, `DispatchEntry`: one queued dispatch, its pinned buffers, the bytes copied for the master, and one job of a batch with the run of its kernel |
| `dispatch_run.hpp` | `DispatchRun`, `make_whole_task_run()`, `make_part_run()`: how one job submits on a queue, a whole task through its `Kernel` or a part through `PartKernels` |
| `dispatch_recorder.hpp` | `DispatchRecorder`: the graph each batch runs on, the borrowed buffers, the run |
| `dispatch_settler.hpp` | `DispatchSettler`: the commit and output stream of a job that ran, every failed `TASK_RESULT`, the task counters |
| `held_tasks.hpp` | `HeldTasks`: the task ids held until their result leaves |
| `operand_pinner.hpp` | `OperandPinner`, `PinFailure`: the buffers of one job in one memory space, pulled when the worker does not hold them |
| `worker_buffer_cache.hpp` | `WorkerBufferCache`, `CacheStatus`: cached buffers by memory space, chunk assembly, eviction |
| `cache_lease.hpp` | `CacheLease`: one pin on the memory of a cached buffer |
| `cache_budget.hpp` | `CacheBudget`, `plan_cache_budget()`, `K_UNSIZED_DEVICE_CACHE_BYTES` |
| `dispatch_executor_log_category.hpp` | `K_DISPATCH_EXECUTOR_LOG_CATEGORY` |

## dispatch_plan.hpp

The decisions of the executor are functions of plain values. `admit_dispatch()` answers `Queued`,
`QueueFull` or `Stopping` from the queue length, its bound and whether `stop()` began.
`judge_job()` names, in this order, an unknown operation and a device the worker does not have, or lets
the job `Run`. `reads_a_written_buffer()` tells whether a job reads a buffer the running batch
writes, which then opens the next batch. `usable_chunk_bytes()` cuts the master's chunk size to what
one frame carries, and takes that for 0. The executor asks them and acts on the answers.

## dispatch_executor.hpp

The exec thread takes the queued jobs into one batch: it checks each job's kernel and device, has
`OperandPinner` pin its buffers, records one task per job and runs the batch as one run of the
executor's `Graph`. `DispatchSettler` reports a job on the pool thread that ran its kernel, as the last
step of its task, so the master can fill its place while the rest of the batch runs; the exec thread
reports the jobs a failed run never started. `step()` does the same for one batch on the
calling thread, so a caller that owns the cache and the transport drives the executor without the
thread. The executor reads no time itself: `pull_idle_timeout` bounds the cache's wait for a chunk.

A job whose kernel is a host kernel is pinned in host memory, any other one in the memory of the
device its dispatch names. Three things end a batch: an empty queue, a job that reads what a whole
task of the batch writes, and a job the cache has no room for beside the batch. The last two are the
first jobs of the next batch. A job that has no room in an empty batch fails, with
`OutputAllocationFailed` for an output and `InputUnavailable` for an input. A part's outputs do not
end a batch, since a part leaves no version in the cache that a later job could read; so the parts of
one node run side by side even when each updates the operand they share.

An operation registered with `KernelRegistry::register_host_kernel()` is recorded with a host form
(`Recorder::task(access, body, host_form, placement)`): on a host runtime the batch runs it where a
device runtime runs the queue body, so the executor is driven small on `Runtime::create_host()`.

### Parts

A dispatch whose range is not `[0, 0)` (`TaskDispatchMessage::runs_whole()` is false) is one part of
a split node. Its refusals reach the master as the task's result:

| The dispatch | Ends as |
| --- | --- |
| A part of an operation with no part kernel (`KernelRegistry::has_part_kernel()`) | `PartUnsupported`; the master reruns the part and sends that worker no more parts |
| A whole task of an operation with no kernel | `UnknownOperation` |
| Any part on a worker whose `DispatchExecutorOptions::has_device_queues` is false | `PartUnsupported` |
| A part whose first index is not below its last | `KernelFailed` |

The worker agent sets `has_device_queues` from `ExecutionEngine::runs_queue_bodies()` of its runtime,
which is false only for the host engine.

Each entry gets its `DispatchRun` when it is built, from `make_whole_task_run()` or
`make_part_run()`, so `DispatchEntry::execute()` submits through it without asking which. The part run
hands the part to the registry as a `PartKernels`: the operation, the dispatch's parameters,
`SplitPart{0, part_first, part_last, 0, 1}`, the device's queue, the events of the tasks before it, and
`BoundOperands::of_bytes()` over the operands. Each output stands at the position its `PartOutput`
names, and the inputs take the positions left, in order. An operand the part updates arrives twice:
as an output at its own position and, with its old bytes, as one of the last inputs, which lands past
the operands the split binds.

The settler sends a part's outputs as the bytes of their runs only, each chunk at its offset, in run
order, the last chunk of an output flagged last.

### What stays in the cache

`DispatchSettler` commits the outputs of a job as the buffer's next version when the job was a whole
task, its kernel finished and its master is still connected. It discards them in every other case:
only the runs of a part hold the version's bytes, a kernel that threw may have written anything, and
a version a lost master named means nothing to the next one.

## operand_pinner.hpp

`pin(job, space)` returns one `CacheLease` for each input and output, or the first buffer it could not
pin with the reason. It pins the outputs the job only writes, then asks for every input and waits for
them, then pins the outputs the job also reads. The requests of one job therefore leave together, and
an output the job also reads takes its input's memory. A buffer the job reads and writes has one
address in both lists.

Pulls that are still open when a job fails go on without it, and serve the next job that asks.
`abandon_pulls()` ends all of them when the connection to the master ends.

## worker_buffer_cache.hpp

The cache keeps at most one instance of a buffer in each memory space. `begin_input()` finds the
version in the space, copies it from another space, joins a pull that is on its way, or opens a pull;
`wait_input()` waits for the last two. `pin_output()` gives the memory the buffer has in the space when
its size fits, else new memory.

Bytes go in and out through the `HostAccess` port and never through an address: `accept_chunk()`
runs on the reader thread, and on Windows a CUDA device makes its managed memory unreachable for the
host while a kernel runs. An `InstanceAllocator` makes the memory: device USM for a device's space and
pinned memory for the host's.

`accept_chunk()` takes the chunk an open pull needs next and ignores every other one. A chunk that
does not fit its buffer, or that the device refuses, ends the pull as `Aborted`. A pull that waits for
a chunk that was lost ends as `TimedOut`: the cache reads its `Clock` whenever it opens a pull or takes
a chunk, and `wait_input()` ends the pull once the last of either is the idle timeout ago.

## cache_lease.hpp

A `CacheLease` holds one pin. While it lives, the cache neither frees the memory nor evicts it nor
pulls into it. `commit(version)` makes the memory the buffer's newest version and lets older copies in
other spaces go; `discard()` takes it out of the cache at once, and the memory is freed with its last
lease. `read()` copies bytes to the host from whatever space the memory is in. A lease must not
outlive the cache.

## cache_budget.hpp

`CacheBudget` holds a total and the most each space may keep. `plan_cache_budget(requested, device
memory, host memory)` fills it:

| `requested` | Each device | Total | Host memory |
| --- | --- | --- | --- |
| 0 | Half of its memory; `K_UNSIZED_DEVICE_CACHE_BYTES` (1 GiB) when it reports no size | The sum over the devices | The total, at most half of the machine's memory |
| Other | `requested` | `requested` | The same |

A full space evicts its own unpinned buffers, the one used longest ago first. A full total evicts from
every space.
