# device

The device inventory and the SYCL queues built on it.
The module is internal: its headers are for the other modules of the library and are not installed.

## What the module owns

- The inventory: one `DeviceDescription` per device (index, name, kind, backend, NUMA node, memory,
  compute units). `DeviceQueueSet::devices()` returns it.
- Every SYCL queue of every device, in one table with four slots per device: in-order or not,
  times profiling or not.
- The SYCL contexts those queues are in: one per platform, made for this set alone.
- The routing from a NUMA node to the devices that sit on it.

The set is built once, from a `std::vector<DeviceDescriptor>` and the profiling flag, or from a
`std::vector<DeviceDescription>`, a `QueueFactory` and the profiling flag, and does not change
afterwards. The descriptor form builds its queues through a `SYCLQueueFactory` over the
descriptors' devices. There is no re-probe. A reference to a queue or to the inventory stays
valid until the set is destroyed.

## What it depends on

`core` (`export.hpp`, `error.hpp`, `common.hpp` for `K_MAX_NUMA_NODES`), `log` (`logger.hpp`), `profile` (`profile.hpp`), `sycl`
(`error_translation.hpp`, which every catch of the module goes through) and SYCL.
It includes no header of `topology`, `execution`, `scheduler`, `graph`, `memory` or `api`. The
caller turns whatever it discovered into descriptors; the module never asks the machine what
devices exist.

The sources are `modules/platform/device/source/device_queue_set.cpp`, `numa_route_table.cpp`,
`platform_contexts.cpp` and `sycl_queue_factory.cpp`.

## Public headers

| Header | Declares |
| --- | --- |
| `device/device_descriptor.hpp` | `DeviceDescriptor`, a SYCL device with its `DeviceDescription` |
| `device/queue_flavour.hpp` | `QueueFlavour` and its comparison |
| `device/device_queue_set.hpp` | `DeviceQueueSet` |
| `device/integrated_device.hpp` | `is_integrated()` and `shared_pool_of()` |
| `device/queue_factory.hpp` | `QueueFactory`, the port the set builds every queue through, and `properties_of()` |
| `device/sycl_queue_factory.hpp` | `SYCLQueueFactory`, the factory over SYCL devices |
| `device/platform_contexts.hpp` | `PlatformContexts`, the contexts of a device list, one per platform |
| `device/equal_groups.hpp` | `number_equal_groups()`, which numbers the groups of equal keys of a list |
| `device/in_memory_queue_factory.hpp` | `InMemoryQueueFactory`, a factory of host queues that records each build |
| `device/numa_route_table.hpp` | `NUMARouteTable`, the routes from a NUMA node to its devices, built from NUMA ids alone |

## Behaviour of the set

`DeviceQueueSet` owns every device queue. Five rules hold.

1. **`wait_all()` waits for every built queue**, including profiling and chain queues. It calls
   `wait_and_throw()` inside a `try`, so the asynchronous handler rethrows where the wait is, and it
   returns `Result<void>`: `KernelFailed` with the text of the first error, after every queue was
   waited for. `raise_asynchronous_errors()` is its sibling that does not wait: it calls
   `throw_asynchronous()` on every built queue through the same ladder, and the engine calls it
   when a scheduled run has drained.
2. **The NUMA fallback is resolved and logged at construction.** `queue_or_numa_local()` logs
   nothing on a lookup. Construction logs one WARN that lists the nodes below the highest populated
   one that hold no device, and one INFO that states the rule for every id outside the table.
3. **A bad device index stops the process.** `require_index()` checks it with `SR_VERIFY`, and the
   message carries the index and the device count.
4. **A device whose plain queue is in-order has two queues.** See "One slot per flavour" below.
   No CPU or GPU is affected.
5. **`device_of()` also answers for an admitted queue.** `admit(queue, index)` names the device of a
   queue the runtime built outside the set, such as the private queue a replay records, and
   `dismiss(queue)` ends that. The admitted queues have a lock of their own, which `device_of()`
   takes only when no built slot holds the queue it was asked for.

## device_queue_set.hpp

### The plain queue

Each device has one plain queue, in the context the queue factory gives it. A device that is
neither a CPU nor a GPU gets an in-order queue, because an FPGA or a custom accelerator may not
support out-of-order queues. When the set is built with `profiling` true, every plain
queue carries `enable_profiling`, so a profiled run pays no first-use latency.

A descriptor whose NUMA node is negative or not below `K_MAX_NUMA_NODES` is placed on node
0, with a WARN that names the device and the value it reported. `devices()[i].numa_node` holds
the node the device was placed on. `devices()[i].index` is always `i`, whatever the descriptor
carried.

### The queue factory

`QueueFactory` answers, per device, whether its plain queue must run in order and which driver
it reports, and builds a queue of a flavour, in a given context or in one it chooses. The set asks it
for every queue it holds, and builds none at construction: a plain queue on its first use, a
lazy flavour on its first use in the context of the device's plain queue.

`SYCLQueueFactory` builds on the SYCL devices it was given; a device that is neither a CPU nor a
GPU needs an in-order plain queue, and every queue rethrows its asynchronous errors when asked.
A queue built in no given context is in one of the factory's `PlatformContexts`: the factory's devices
of one platform share a context, made on the first queue that needs it, and no other factory has it.
So two runtimes of one process share no context, and neither shares one with a `sycl::queue` the
caller makes, which SYCL puts in the platform's default context. The reason is in
[the replay design](../../../docs/design/GRAPH_REPLAY/DAG_REPLAY_AND_BATCHING.md#one-sycl-context-per-runtime-and-platform).
`InMemoryQueueFactory` holds no device: each `make()` builds a queue on the SYCL CPU device
(`sycl::cpu_selector_v`), or on the first device of a given context, so the queues of two
devices are two different queues and no accelerator is touched. A queue is a device, so a test
that builds one through this factory is a medium boundary test. Which devices
need an in-order queue is a list given at construction, the driver of device i is
`in-memory i`, and `builds()` returns every build with its device, flavour and whether it was
built in a given context. Both pass `QueueFactoryContract` (`tests/support/queue_factory_contract.hpp`).

### A set of host devices

`DeviceQueueSet(std::vector<DeviceDescription>)` holds an inventory and no queue slot. It builds no
SYCL device. A host runtime's context does not use it: its set is built over an
`InMemoryQueueFactory`, so it holds host queues. `count()`, `devices()`, `is_gpu()` and
the NUMA routes answer from the descriptions as for any set, and a NUMA node out of range is
placed on node 0 without a log line. `queue()` in either form, and `queue_or_numa_local()`, stop
the process through `SR_VERIFY`, naming the device: a host runtime submits nothing to a device.
`plain_queues()` is empty, and `wait_all()` and `raise_asynchronous_errors()` have nothing to
visit. `shares_context(first, second)` answers whether two devices share a SYCL context, and is true for every
pair of a host set; `free_memory(index)` answers the device's free memory, or the memory its description
states for a host device. Neither builds a queue the set does not hold. No caller asks a set whether it holds queues: a copy goes through `USMAllocator::copy()`
to the memory source, and a device's driver is `DeviceDescription::driver_version`, which the
device set reads from the factory at construction, without building a queue.

### One slot per flavour

`queue(index, flavour)` returns the queue in the slot the flavour names, and builds it on first
use in the plain queue's context. The plain queue sits in the slot of its own flavour, so
asking for that flavour returns the plain queue itself.

On a CPU or a GPU the slots hold:

| Call | Queue |
| --- | --- |
| `queue(i)` | plain |
| `queue(i, {false, true})` | the plain queue when the set profiles, else a second queue |
| `queue(i, {true, false})` | in-order |
| `queue(i, {true, true})` | in-order with profiling |

On a profiling set, `queue(i, {false, false})` is an out-of-order queue without profiling.

A device whose plain queue is in-order never gets an out-of-order queue, so `in_order = false`
resolves to the in-order slot there. `served_flavour(asked, plain_in_order)` (`queue_flavour.hpp`)
holds that rule as a value function. On such a device, the in-order slot and the plain queue are one
queue, and the in-order profiling slot and the profiling queue are one queue.

`has_profiling_queue(i)` is true once either profiling slot of device `i` is built. It builds
nothing.

### Thread safety of the lazy build

Each slot holds a `std::optional<sycl::queue>`, a `std::once_flag` and a `std::atomic<bool>`.
`queue()` in either form builds through `std::call_once` on the slot's flag, so two threads that
ask for the same unbuilt queue get one queue, and the second waits for the first. If the build
throws, the flag stays unset and the next call tries again.

The builder sets the atomic flag after the optional is constructed. `has_profiling_queue()`,
`wait_all()` and the destructor do not go through `call_once`; they read the flag and touch the
optional only when it is set, so none of them can see a half-built queue.

The table is sized once in the constructor and never resized. That is why a returned reference
stays valid.

### NUMA routing

The constructor builds a `NUMARouteTable` from the NUMA node of each device, with one route per
NUMA node, from node 0 to the highest node that holds a device. The table holds values and touches
no device, so its decisions are tested without one. A route is the ascending list of the device indices on that node. A node
in that range with no device, and every id outside the range (negative ids included), takes the
fallback route: all devices.

`device_for_numa(numa)` returns the first device of the route. That is the lowest-indexed
device on the node, or device 0 on the fallback route. The answer is the same on every call and
every thread.

`queue_or_numa_local(device, numa)` returns `queue(*device)` when a device is given. With no
device it rotates over the route, one step per call, with a cursor that belongs to the calling
thread. A node with
devices has its own cursor. All fallback routes share one cursor per thread, so a thread that
alternates between two device-less nodes still advances one step per call. The cursors are
`thread_local` and therefore shared by every set in the process. The rotation itself is
`NUMARouteTable::device_or_next(device, numa, cursor)`, which advances a `RotationCursor` the
caller owns; the set passes it the calling thread's cursor.

The rotation spreads tasks that name no buffer over the devices of a node. It is also the cause
of the first entry in `docs/backlog/README.md`: a kernel that captured USM of one
device can be submitted to another. The two functions are separate so that a caller who needs a
stable device, such as an allocator, uses `device_for_numa`.

An empty set has no route to anything, so asking it for one is a broken precondition and both
functions stop the process through `SR_VERIFY`. `RuntimeContext::create()` returns `Unsupported`
before it builds a set from an empty device list.

### The destructor

The destructor calls `wait_and_throw()` on every built queue. An asynchronous device error that
surfaces there is logged as a WARN with the device index and name, and the destructor
continues; a destructor that threw would terminate the process. The owner of the set must stop
everything that submits work before it destroys the set.

### What the set logs about queues

The device line of the constructor is an INFO that names the device, its SYCL backend, its driver
version (`unknown` when `sycl::info::device::driver_version` throws; a DEBUG line then gives the
exception text), its NUMA node, memory and compute units.

The first request for a flavour that no earlier call built logs one DEBUG with the device, the
flavour and the milliseconds the build took. When the device's plain queue is in order and the
request asked for an out-of-order queue, a second DEBUG says the in-order one is served. A later
request for the same slot logs nothing.

### What the set records

`wait_all()` writes the fine zone `wait.queues` through the `profile` front, so a profile shows
how long the runtime waited on its queues. The runtime builds the set with `profiling` false: a
device's profiling queue is built lazily by flavour when the first timed run asks for it, which is the
first run after an observer is added to the runtime.

### What the set does not log

A failure while a plain queue is built leaves the constructor as the exception SYCL threw. The
set does not log it.

## device_memory_probe.hpp

`DeviceMemoryProbe` is the `MemoryProbe` of one device of a `DeviceQueueSet`: the total is the
memory of the device's description, and the free bytes are what `DeviceQueueSet::free_memory()`
answers. `RuntimeContext` builds each device's `DeviceMemorySpace` through it. An optional total
limit caps the total and the free bytes the probe reports, so an integrated device cannot offer
more than the host memory it shares.

## integrated_device.hpp

`is_integrated()` tells whether a device draws its memory from system RAM. It asks
`sycl::info::device::host_unified_memory`, which SYCL 2020 deprecates but DPC++ and AdaptiveCpp
still answer. A backend that does not answer, or throws, counts as discrete. HIP's integrated
attribute is not reachable through SYCL, so a HIP integrated GPU reads as discrete until the
backend reports it. `RuntimeContext` stores the answer in `DeviceDescription::integrated` once, at
discovery. `shared_pool_of()` returns the host's pool id for an integrated device and the device's
own id otherwise, so `usable_pool_bytes` counts the shared RAM once.
