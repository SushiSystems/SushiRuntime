# task

The unit of work the scheduler dispatches and the graph node built on it.
The module is internal: its headers are for the other modules of the library and are not installed.

`task` exists so that `scheduler` and `graph` both include it and neither includes the other:
`Internal::Graph::Node` derives from `Internal::Scheduler::Task`, and the scheduler's poller reads `Node` fields.

## Depends on

| Module | Today's path | Used for |
| --- | --- | --- |
| `core` | `core/export.hpp`, `core/sushi_ptr.hpp`, `core/ref_counted.hpp`, `core/assert.hpp` | Export macro, intrusive pointer, reference count, the check `Node::place_on()` makes |
| `region` | `region/buffer_region.hpp` | The regions a node reads and writes |
| `handle` | `handle/handle_home_reader.hpp`, `handle/device_contexts.hpp`, `handle/bound_operands.hpp`, `handle/element_layout.hpp` | The port that tells a handle's home, host visibility and element layout; the port that counts devices and says which share a context; the view a node's bound pointers are read through |
| `report` | `report/dispatch_width.hpp` | `K_WIDTH_UNKNOWN` |
| `sycl` | `sycl/sycl.hpp` | `sycl::event`, `sycl::handler`, `sycl::queue` |

No header here changes shape with a build flag. A node carries one `Internal::Graph::OffloadState`
pointer, null until `Node::set_live_io()` or a coordinator's `prepare()` fills it.
`OffloadCoordinator::prepare()` takes a compiled graph's nodes and the rules of the placement
snapshot the graph compiled against, and stores those rules in `OffloadState::rules`, the set the
node's `TaskMetadata::placement_rule` points into. What a coordinator needs beyond the seam's
fields it stores behind `OffloadState::payload`.

## Public headers

| Header | Declares |
| --- | --- |
| `task.hpp` | `Internal::Scheduler::Task` |
| `ready_sink.hpp` | `Internal::Scheduler::ReadySink` |
| `task_types.hpp` | `Internal::Graph::TaskType`, `Internal::Graph::TaskMetadata` |
| `task_work.hpp` | `Internal::Graph::TaskWork`, `Internal::Graph::HostWork`, `Internal::Graph::CheckedHostWork` |
| `late_bindings.hpp` | `Internal::Graph::LateBindings`, with the `replay_words` a recording hands a late-bound node |
| `submit_form.hpp` | `Internal::Graph::SubmitForm`, what a recorded command graph may keep of a node's submission (`docs/design/GRAPH_REPLAY/README.md`) |
| `small_event_vector.hpp` | `Internal::Graph::SmallEventVector` |
| `region_link.hpp` | `Internal::Graph::RegionLink` |
| `node_profiling.hpp` | `Internal::Graph::NodeProfiling` |
| `node.hpp` | `Internal::Graph::SuccessorNode`, `Internal::Graph::Node`; `Node::capture_fingerprint` is the fingerprint of the closure the node was described with, and `Node::dispatched_capture()` adds the pointers its operands are bound to, which a replay compares to keep a reused plan's recording (`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, phase 19) |
| `offload_state.hpp` | `Internal::Graph::OffloadPayload`, `Internal::Graph::OffloadState`, the per-node record `Node::offload_state_` points to |
| `offload_sink.hpp` | `Internal::Graph::OffloadSink`, through which a coordinator returns nodes to the scheduler |
| `offload_coordinator.hpp` | `Internal::Graph::OffloadCoordinator`, the seam an offload layer implements |
| `in_memory_offload_coordinator.hpp` | `Internal::Graph::InMemoryOffloadCoordinator`, a test double of the seam that records its calls |
| `in_memory_offload_sink.hpp` | `Internal::Graph::InMemoryOffloadSink`, a test double of the sink that records the nodes it takes back |
| `refusing_offload_sink.hpp` | `Internal::Graph::RefusingOffloadSink`, a test double of the sink that refuses every resubmitted node |
| `recording_task.hpp` | `Internal::Scheduler::RecordingTask`, a host task that counts its runs and completions and submits nothing |
| `node_widths.hpp` | `Internal::Graph::NodeWidths`, `Internal::Graph::snapshot_widths` (defined in `modules/engine/task/source/node_widths.cpp`) |
| `task_submission.hpp` | `Internal::Graph::submit_task`, `Internal::Graph::submit_task_discarding` (defined in `modules/engine/task/source/task_submission.cpp`): submit one task behind its event dependencies and, for `submit_task`, one more event (the trailing `after`, null by default, which the scheduler sets for a node released at its predecessor's submit; `ChainRun` passes none), the one path `ChainRun` and `TaskScheduler` share; both return a `Result`, which holds the error a host body returned |
| `dispatch_device.hpp` | `Internal::Graph::DispatchDeviceScope`, the thread-local scope that names the device a command group runs on |
| `dispatch_events.hpp` | `Internal::DispatchEvents::DispatchEventScope`, the thread-local scope that collects the events a task body hands over |
| `node_placement.hpp` | `Internal::Graph::K_DEFAULT_PLACEMENT`, `Internal::Graph::placement_of`, `Internal::Graph::anchor_of` and `Internal::Graph::anchor_device` (defined in `modules/engine/task/source/node_placement.cpp`): the one anchor rule, the handle a node is anchored to and its owning device, and the device a node runs on |
| `handle_location.hpp` | The memory space of each device (host 0, device i at i + 1), `locate()`, the lowest device instance of a handle, and `resolve_on_device()`, the pointer a node dispatched on a device works on; both read a `HandleResolver` only. `home_device_of()`, the device a buffer belongs to, reads a `HandleHomeReader` |
| `placed_split.hpp` | `Internal::Graph::PlacedSplit` and `Internal::Graph::PlacedSplitAccess`: the parts a partitioner cut a node into, each part's `PartExecutor`, axis range and bytes |
| `split_stage.hpp` | `Internal::Graph::SplitStage`: which commands of a split node one dispatch submits, its parts, its fold or both |
| `part_record.hpp` | `Internal::Graph::PartRecord`: the device, operation kind, operations and submit, start and end times of one part, the record a profiled run keeps per part |
| `run_work_scope.hpp` | `Internal::Graph::RunWorkScope`, the thread-local scope a debug build opens around a node's body, a batch prelude and a run observer, so a host access inside one is not reported |
| `split_dispatch.hpp` | `Internal::Graph::SplitDispatchPart`, `Internal::Graph::SubmittedPart`, `Internal::Graph::PartSubmissions` and `Internal::Graph::dispatch_split` (defined in `modules/engine/task/source/split_dispatch.cpp`): hand a split node's parts, then its join, to a `PartRunner` and return the node's one event; a part on an executor the runner does not reach is refused before any part is submitted |
| `part_runner.hpp` | `Internal::Graph::PartOrder` and `Internal::Graph::PartRunner`, the port that runs one command of a split node (a part, the fold or the join) on its `PartExecutor`; `dispatch_split()` reaches an executor only through it |
| `routed_part_runner.hpp` | `Internal::Graph::RoutedPartRunner`, the `PartRunner` that hands a command on a `LocalQueue` to the local runner and one on a `WorkerDevice` to the remote runner, and the join to the local runner |
| `remote_part_runner.hpp` | `Internal::Graph::RemotePartRunner`, the `PartRunner` of workers' devices, which an extension installs |
| `queue_part_runner.hpp` | `Internal::Graph::QueuePartRunner` (defined in `modules/engine/task/source/queue_part_runner.cpp`), the `PartRunner` of this machine: it submits through a `PartKernels` on the `LocalQueue`'s queue with the node's pointers bound there, and refuses a `WorkerDevice` with `InvalidArgument` |
| `kernel_pointers.hpp` | `Internal::Graph::KernelAddressing`, `Internal::Graph::KernelPointerSlot`, `Internal::Graph::home_is_host_visible`, `Internal::Graph::make_kernel_pointer_slot`, `Internal::Graph::KernelPointers` and `Internal::Graph::KernelPointerScope` (defined in `modules/engine/task/source/kernel_pointers.cpp`): whether a node may leave its home device, and the pointers a node's kernel receives, bound on the node's device at each dispatch; `KernelPointers::size()` and `handle_of()` name the buffer at each operand position, which a split's `OperandMap` counts. The header names `handle` types only: a slot is made from a `HandleHomeReader`, and the bound table is read through `BoundOperands` |
| `placement_memory.hpp` | `Internal::Graph::PlacementMemory`, the memory facts `placement_of()` and the chain classifier read: the device of a handle's buffer, the device count, the shared contexts and whether a handle's home is host visible |
| `usm_placement_memory.hpp` | `Internal::Graph::USMPlacementMemory` (defined in `modules/engine/task/source/usm_placement_memory.cpp`), the port answered from a `HandleHomeReader` and a `DeviceContexts` |
| `in_memory_placement_memory.hpp` | `Internal::Graph::InMemoryPlacementMemory`, a test double of the port that answers from handles a test records |

## Metadata of a node

`TaskMetadata` carries the label (`name`), the operation, the placement class and key, the
determinism contract and an optional `NodeCost`. The cost is absent unless the recorder stated one;
the graph module copies it into the plan's node table.

## The host form of a launch

`Node::host_form` holds the launch as a loop on the calling thread: the recorder fills it for a
launch over a count or an `Extent`, whose kernel takes an index the host can build. The host
runtime's engine runs it in place of `work`, which needs a `sycl::handler`. The engine calls
`Node::run_on_host()`, which runs a native host node's work or the host form, returns what either
threw as an `Error`, and refuses a node with an `NdRange`, a raw command group or a queue body with
`Unsupported`; the refusal lives with the node kinds. The device engines never read it.

## The events a body hands over

A host-work body that submits several kernels returns one event, which the successors wait on, and
hands each kernel's event to the dispatcher with `note_dispatch_event()` (declared in
`modules/surface/api/include/SushiRuntime/api/graph/dispatch_events.hpp`). The dispatcher opens a
`DispatchEventScope` around the body only while the plan records device timing; the scope collects
into a vector on the calling thread, and `note()` does nothing when no scope is open. Scopes nest and
restore the outer one. The pointer is a `thread_local` defined once in `source/dispatch_events.cpp` and
exported, so the library and every program linked to it see one instance; an inline definition
would give each DLL its own. The returned event must complete after every handed-over event, since
the dispatch is timed across the handed-over ones and completes with the returned one. The body
signature and `execute_host()` are unchanged.

## The device a command group runs on

SYCL hands a command group its handler and no device. `submit_task()`, `submit_task_discarding()` and the
recording of a replay open a `DispatchDeviceScope` over the queue's or the graph's device around
`Task::execute()`, and the API's `dispatch_device()` reads it. The slot is a `thread_local` defined once
in `source/dispatch_device.cpp` and exported, for the reason the event slot above is.

## The pointers a kernel receives

A capture launch records each buffer's home address at `add()`. When the coherence planner runs the
node on another device, the kernel must read the instance there. `Node::kernel_pointers_` holds one
`KernelPointerSlot` per pointer: the buffer's handle, the home address and the home device.
`Node::execute()` calls `KernelPointers::bind()` with the node's device, `cached_queue_index_`, and
opens a `KernelPointerScope` around the work; the capture launch's command group reads the table
from the scope while it is built. `Node::execute_host()` does the same around a task's queue body,
which reads the table through `bound_operands()` for every kernel it submits. The scope hands out the node's table as one `BoundOperands` view (`KernelPointers::operands()`): the pointers of the last bind with the element layout of each slot's buffer. The API's `bound_operands()`, a capture launch, a part kernel and the consumer libraries read that view and no other copy of the table. Both go through `Node::bound_pointers()`, which binds to the cached device, or, for a node with no cached device, calls `KernelPointers::bind_home()`, so the body still reads its operands at their homes; `run_on_host()` binds home too, since a host run has no device. A node with no table runs its work as before.

A host node whose body can fail sets `Node::checked_host_work`, a `CheckedHostWork` that returns
`Result<sycl::event>`. `Task::execute_host_checked()` is the one entry the submission calls for a
host task: the default wraps `execute_host()`, and `Node` runs `checked_host_work` when it is set,
inside the same `KernelPointerScope`. The error it returns reaches `submit_task()` and the scheduler
without a throw.

`bind()` keeps the home address of a slot whose home device is the node's device and reads no
directory. Any other slot is resolved with `resolve_on_device()`, which is lock-free. A buffer with
no instance there keeps its home address only when its slot is host visible; otherwise `bind()`
fails its `SR_VERIFY` with a message naming the handle's slot and generation and the device, since
the coherence plan should have copied the buffer there. `home_binds()` and `resolved_binds()` count
the two cases.

`make_kernel_pointer_slot()` builds a slot from a `HandleHomeReader` once, when the node is
built, so `bind()` reads no entry kind. The slot also takes the element layout of the buffer, which
the view checks a typed read against. The home device is the lowest device whose instance is the
recorded address. The home is host visible when its instance lives in host or shared USM
(`HomeMemory::HostAccessible`), whatever the map says of its space: a host write lands in that memory, so
it stays current even when the map last marked only the host space valid. Otherwise it is host visible
when the reader says the home space holds the instance (`HandleHome::resident`) and one of these is true:

- the home is the host space;
- the kind is unknown (`HomeMemory::Unknown`) and the handle carries `HandleFlags::Borrowed`. The runtime is not told the
  kind of borrowed caller memory, and whoever borrowed it vouches that the devices reach it.

A planned buffer with no home instance yet, and device USM, are not host visible.

A `Dynamic`'s device count and device base slots go through the same table: the recorder appends
the count slot's buffer, then the base slot's, to the node's pointers, and `read_late_window()`
reads both addresses from the table the dispatching node bound. A slot in host or shared USM keeps
its home address on another device legitimately; one in device USM is bound to that device's instance
like any operand.

### The parts of a split node

`dispatch_split()` submits every part of a `NodeSplit` in slice order, then the node's join, and
waits on nothing. It first refuses with `InvalidArgument` a part that does not start on the split's
`grain` or end on it or at `extent`, then the first part whose executor `PartRunner::reaches()`
refuses. Each part becomes one `PartOrder` handed to `PartRunner::run()`. `QueuePartRunner` calls
`KernelPointers::bind()` with the part's device and calls `PartKernels::submit()` with the split's
operation and parameters, the part, that device's queue, the node's input events and the bound operands as a `BoundOperands`. The next bind
overwrites the table, so the view is valid during the call only and a kernel copies the pointers it
reads. A node with no table gives an empty view. When a submit fails, `dispatch_split()` waits on the
parts already submitted and returns the error; that is the only wait it makes, and it is kept: the
scheduler reports the failed node at once, and a reported node's buffers may be freed while a part
still writes them. A failed submit, of a part or of the fold, fails the node.

`PlacedSplit::stage`, a `SplitStage`, says what the dispatch submits. `PartsAndJoin`, the default,
submits the parts and then the join below; it is the form of a node no coherence plan touched, whose
parts share one memory space. `Parts` submits the parts alone and joins their events. `Join` submits
the fold alone over `[0, extent)` on the one entry's device, after the node's input events. A
`PartSubmissions` passed in receives each part's device, range, event and a reading of its
`steady_now` taken before the submit; the fold is never in it.

It returns the node's one completion event:

- `JoinKind::None` has no join: the event is the one part's event, or, for several parts, a barrier
  on the join queue over every part's event when every part ran in that queue's context, and a
  no-op host step that depends on them otherwise. Successors wait on it, so
  they wait on every part and on nothing else on those queues.
- `JoinKind::Fold` submits the fold operation once, on the first part's device, after every part's
  event, with the part `[0, extent)` (index 0, count 1), the split's parameters and the node's operands
  bound on that device. Its event is the node's event.

The first part is the one with the lowest range, so the fold runs on that part's device.
`dispatch_split()` hands every part, the fold and the join to the `PartRunner` it is given and
learns nothing about machines. The scheduler gives it a `RoutedPartRunner` over a `QueuePartRunner`
and the `RemotePartRunner` an extension installs: a part on a `LocalQueue` runs here, a part on a
`WorkerDevice` goes to the remote runner (`WorkerPartRunner` of `offload_coordination`), and with no
remote runner such a part is refused.

#### How the partials reach the fold

A fold reads buffers, not host values. A split with `JoinKind::Fold` names an operand that holds the
partials, and its `writes` map gives each part a region of that operand from its range: a band whose
offset grows with `first`, one partial per grain, so the part `[first, last)` writes the partials
`first / grain` up to `last / grain`. Parts are cut on `grain` and write disjoint bytes, so the
partials sit in the operand in ascending range order whatever the cuts were. The fold kernel is
called with the range `[0, extent)` and reads the partials operand from its start, `extent / grain`
partials rounded up, in that order, and writes the result where the split's other operands say. The
runtime guarantees the cut alignment and the order; the arithmetic is the consumer's.

Every part gets the node's input events, not only those of the producers of the regions it reads.
That costs nothing: the scheduler dispatches a cut node only after every predecessor, planned copies
included, has completed, so no producer event is still pending when the parts are submitted. The
node's input events are the manual `sycl_deps`, which name no region.

`Node::placed_split` holds the parts `apply_partition()` gave a node, null for a node that runs
whole. When the coherence planner runs with parts, a split with `JoinKind::Fold` becomes two nodes:
the cut node with stage `Parts`, and a fold node after it with stage `Join`, which reads the partials
on its own device after the planned copies brought them there (`modules/engine/coherence/README.md`,
"Fold nodes"). `Node::hand_successors_to()` moves the cut node's successors to the fold node.
`Node::submitted_parts` holds what a profiled dispatch's `PartSubmissions` collected until the poller
reaps the node. `PlacedSplit::parts` is contiguous so the step driver hands it to `dispatch_split()` as is, with
`Node::kernel_pointers()`, the narrow accessor of the node's table. `PlacedSplit::access` holds the
bytes each part reads and writes, one range per run the split's `OperandMap`s give that part, which
the coherence planner plans part by part.

### Which nodes may leave their home device

`Node::kernel_addressing` says whether a node's kernel may run away from the home of its data.
It defaults to `KernelAddressing::FixedToHome`. The node builder in the API sets it to
`Rebindable` only for a capture launch and a task recorded with its operands' handles, whose
descriptions set `NodeDescription::rebindable`, because every address their kernels read comes
from the table. A launch, a raw command group, an untracked node, a task body without handles, a host body, a `State` rule and a dynamic node capture raw addresses
in their own closures and stay fixed. The flag is never inferred from the table: a dynamic node
has a table for its device slots and is still fixed. A fixed node may still run on another
device where its raw addresses hold; "Placement rule order" says where.

`home_is_host_visible()` holds the host-visibility rule above. `make_kernel_pointer_slot()`,
`USMPlacementMemory::host_visible()` and the API's coherence planning
(`modules/surface/api/source/region_coherence.cpp`) all call it, so the rule is written once. One thread dispatches a node at a time, so
the table takes no lock. The scope's pointer is a `thread_local` defined once in
`source/kernel_pointers.cpp` and exported, for the reason given for `DispatchEventScope`.

## Placement rule order

`placement_of()` returns the device a node runs on, or a refusal, in this order:

1. A stated device (`Node::place_on()`) on a node whose first write region, else first read
   region, a device owns: the stated device when the node is `KernelAddressing::Rebindable`, whose
   table rebinds each captured buffer to the instance on the stated device while the coherence
   planner copies the regions there. A node `FixedToHome` runs where its raw addresses are valid:
   on the stated device when no region lies in another SYCL context and no region's home is device
   USM of another device. Otherwise it gets an `ErrorCode::InvalidGraph` error naming the device
   that holds the memory, "in another SYCL context" or "as device USM", and the raw addresses.
   A region's home counts as device USM when `PlacementMemory::host_visible()` says no; that port
   answers through `home_is_host_visible()`, the one rule of host visibility. The node is never
   moved silently. A stated index past the devices is returned as stated, for the dispatch to
   refuse.
2. No stated device: the owner, with the same check as rule 1 for a node `FixedToHome`.
3. No owner: the stated device, else `K_DEFAULT_PLACEMENT`. A node whose buffers are all
   `Residency::Planned` and hold no instance on any device has no owner, and so has one whose only
   instance is the host's after a `write_range()`, so it runs on the default device until a
   stated device or the partitioner places it; the coherence planner then allocates its buffers
   there.

The function needs no queue. It reads both answers through `PlacementMemory`, which is asked about
a region's `GlobalHandle`; the form that takes a `DeviceContexts` and a `HandleHomeReader` wraps them
in `USMPlacementMemory`. Its `owning_device()` is `home_device_of()`: the device the buffer was made
on, and for a buffer made on no device, such as a planned one, the lowest device that holds an
instance. A coherence plan adds instances on other devices before a node's first dispatch, so a rule
that asked for the lowest device alone would run a node away from the device the plan was made for.
The allocator keeps no address table and answers only `shares_context()`. A test passes
`InMemoryPlacementMemory` and needs no device. The scheduler's `place_for_dispatch()` passes the refusal on and
refuses an index past the device count; `modules/engine/scheduler/README.md` holds why.

The notes on why each symbol is the way it is are in `modules/engine/graph/README.md` and
`modules/engine/scheduler/README.md`; each header's file block cites the page that holds its
notes.

## refusing_offload_sink.hpp

`RefusingOffloadSink` is the in-memory adapter of `OffloadSink` for the path where the sink refuses a
node: `resubmit()` counts the call, in `refusals()`, and throws `std::runtime_error`; the other two calls
take their node and do nothing. It is a test double beside the port it implements.

## Designs

<!-- designs:begin -->
- [LAYERED_EXECUTION](../../../docs/design/LAYERED_EXECUTION/README.md): What SushiRuntime adds so that SushiBLAS, SushiAI and SushiEngine can say where their work runs without writing it into their code: a placement vocabulary on every node, a description of...
<!-- designs:end -->
