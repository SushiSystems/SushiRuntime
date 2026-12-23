# worker_types

The module holds the public types a worker and the bricks it is built from share: the view of a
buffer a kernel reads or writes, the registry of the kernels a worker can run, and the counters of
a worker agent. They sit below `distributed` so that `dispatch_executor` and `distributed` both use
them without one depending on the other. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`. The headers
keep the include paths they had in `distributed`.

It depends on `core`, `api`, `handle` and `machine`, and its source on `log`.

## Public entry points

| Header | Holds |
| --- | --- |
| `distributed/buffer_view.hpp` | `BufferView` |
| `distributed/kernel_registry.hpp` | `KernelRegistry` and its `Kernel` form |
| `distributed/worker_statistics.hpp` | `WorkerStatistics` |

## buffer_view.hpp

`BufferView` names bytes: an address and a size. `as<T>()` types the address as the element asked
for. A kernel receives its inputs and outputs as views, and what it was registered with decides where
it may touch them:

| Registered with | Touches its views | Memory on a worker |
| --- | --- | --- |
| `register_kernel()`, `register_part_kernel()` | In work it submits to the queue it was given | Device memory, which the host cannot read by address on a GPU |
| `register_host_kernel()` | On the thread that calls it | Pinned host memory |

On the master a task that runs as a local fallback is handed the master's own buffers. A buffer that a
host kernel touches there is allocated with `Residency::Host`: on Windows a CUDA device makes its
`Residency::Shared` memory unreachable for the host while any kernel runs, and the access ends the
process.

## kernel_registry.hpp

`KernelRegistry` maps an operation to the kernel that runs it. It is open until a `WorkerAgent` is
built with it and sealed from then on, so no thread writes it while the exec thread reads it. A
registration on a sealed registry, or of an empty `Kernel`, stops the process with a message that
names the cause.

`register_host_kernel()` registers a `HostKernel`, which takes the views and the options and no
queue. `find()` then answers a `Kernel` that ignores its queue and calls it, so a device runtime
runs it like any other, and `find_host()` answers the host kernel itself. A worker on a host
runtime, which holds no queue, runs only host kernels. A kernel that computes on the CPU, writes a
file or calls a library that takes host pointers is registered here and not with
`register_kernel()`.

`KernelRegistry` is also a `PartKernels`. `register_part_kernel()` registers the kernel that runs one
part of a split for an operation, under the same seal; `has_part_kernel()` answers whether one is
held, and `submit()` runs it. The part kernels are held apart from the whole kernels, in a
`LocalPartKernels`, so an operation may have both. A worker runs a dispatched part through `submit()` with the part's range; see `modules/extension/dispatch_executor/README.md`.

## worker_statistics.hpp

`WorkerStatistics` holds a worker's counters since `start()`: the tasks run, the tasks failed by
cause, the cache's bytes and evictions, the registrations and the reconnects. The executor fills
the task counters, the agent the cache and link ones.
