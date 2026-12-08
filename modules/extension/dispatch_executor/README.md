# dispatch_executor

The module holds the worker's job queue and the thread that runs the kernels a master dispatches,
with the bricks that thread is built from. It is an internal module: its headers reach the modules
that name it and the tests, and are never installed. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

It depends on `core`, `log`, `api`, `device`, `region`, `transport`, `wire` and `worker_types`, and
its source on `frame_transport`.

## Public entry points

| Header | Holds |
| --- | --- |
| `dispatch_plan.hpp` | `admit_dispatch()`, `judge_job()`, `reads_a_written_buffer()`, `usable_chunk_bytes()`, `EnqueueStatus`, `JobVerdict` |
| `dispatch_executor.hpp` | `DispatchExecutor`, `DispatchExecutorOptions` |
| `dispatch_job.hpp` | `DispatchJob`, `DispatchEntry`: one queued dispatch, and one job of a batch with the run of its kernel |
| `dispatch_run.hpp` | `DispatchRun`, `make_whole_task_run()`, `make_part_run()`: how one job submits on a queue, a whole task through its `Kernel` or a part through `PartKernels` |
| `dispatch_recorder.hpp` | `DispatchRecorder`: the graph each batch runs on, the borrowed buffers, the run |
| `dispatch_settler.hpp` | `DispatchSettler`: the commit and output stream of a job that ran, every failed `TASK_RESULT`, the task counters |
| `held_tasks.hpp` | `HeldTasks`: the task ids held until their result leaves |
| `worker_buffer_cache.hpp` | `WorkerBufferCache`: cached buffers, chunk assembly, the byte budget, pins |
| `dispatch_executor_log_category.hpp` | `K_DISPATCH_EXECUTOR_LOG_CATEGORY` |

## dispatch_plan.hpp

The decisions of the executor are functions of plain values. `admit_dispatch()` answers `Queued`,
`QueueFull` or `Stopping` from the queue length, its bound and whether `stop()` began.
`judge_job()` names, in this order, an unknown operation, a device the worker does not have, and a
device outside the context of the cache, or lets the job `Run`. `reads_a_written_buffer()` tells
whether a job reads a buffer the running batch writes, which then opens the next batch.
`usable_chunk_bytes()` gives the chunk size one frame can carry, 256 KiB for 0. The executor asks
them and acts on the answers.

## dispatch_executor.hpp

The exec thread takes the queued jobs into one batch, pins each job's outputs, gets each input from
the cache or pulls it from the master, checks the job's device, records one task per job and runs
the batch as one run of the executor's `Graph`; `DispatchSettler` reports each job. `step()` does
the same for one batch on the calling thread, so a caller that owns the cache and the transport
drives the executor without the thread. The executor reads no time itself: a pull's bound is the
cache's wait for a chunk, set by `pull_idle_timeout`.

An operation registered with `KernelRegistry::register_host_kernel()` is recorded with a host form
(`Recorder::task(access, body, host_form, placement)`): on a host runtime the batch runs it where a
device runtime runs the queue body, so the executor is driven small on `Runtime::create_host()`.
`DeviceQueueSet::shares_context()` answers the device check without a queue.

A dispatch whose range is not `[0, 0)` (`TaskDispatchMessage::runs_whole()` is false) is one part of
a split node. The executor judges it by `KernelRegistry::has_part_kernel()`, so an operation with no
part kernel ends as `PartUnsupported`, so the master reruns the part and sends that worker no more
parts; a whole task whose operation has no kernel ends as `UnknownOperation`. The executor refuses a range whose first index is not below its last as
`KernelFailed`. A worker whose `DispatchExecutorOptions::has_device_queues` is false, as on a host
runtime, refuses every part as `PartUnsupported`, which reaches the master as the task's result. The
worker agent sets that option from `ExecutionEngine::runs_queue_bodies()` of its runtime, which is false
only for the host engine. Each
entry gets its `DispatchRun` (`dispatch_run.hpp`) when it is built: `make_whole_task_run()` or
`make_part_run()`, so `DispatchEntry::execute()` submits through it without asking which. The part run hands the part to the registry as a `PartKernels`: the
operation, the dispatch's parameters, `SplitPart{0, part_first, part_last, 0, 1}`, the device's queue,
the events of the tasks before it, and `BoundOperands::of_bytes()` over the operands: each output at the
position its `PartOutput` names, the inputs in order in the positions left. It then waits on the
returned event and copies the outputs, as for a whole task. The settler sends a part's outputs as the
bytes of their runs only, each chunk at its offset, in run order, the last chunk of an output flagged
last. A part's output is released from the worker's cache rather than committed, since only its runs
hold the version's bytes.
