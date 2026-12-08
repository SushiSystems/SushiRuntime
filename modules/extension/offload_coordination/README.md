# offload_coordination

The module holds the master's side of an offload: the directory of connected workers with their
handshake, liveness and job limits, and the dispatcher that decides whether a node leaves this
machine and sends it. It is an internal module: its headers reach the modules that name it and the
tests, and are never installed. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

It depends on `core`, `api`, `task`, `transport`, `wire`, `link_security`, `cluster_load`,
`machine`, `placement`, `buffer_exchange` and `pending_tasks`, and its sources on `logging` and
`region`.

## Public entry points

| Header | Holds |
| --- | --- |
| `worker_directory.hpp` | `WorkerDirectory`, `HandshakeStep`, `HelloReply`, `RemovedPeer`, `WorkerIdentity` |
| `offload_dispatcher.hpp` | `OffloadDispatcher`, `OffloadDispatcherStatistics`, `K_MAXIMUM_OFFLOAD_ATTEMPTS` |
| `task_description.hpp` | `describe_task()` |
| `offload_handles.hpp` | `OffloadHandles`, `UnreachableCause` |
| `rule_placement.hpp` | `RulePlacement` |
| `held_nodes.hpp` | `HeldNodes` |
| `task_resubmission.hpp` | `resubmit_tasks()`, `order_for_rebuild()`, `reoffer_nodes()` |
| `handle_ownership.hpp` | `classify_ownership()`, `OwnershipStatus`, `K_MASTER_MACHINE` |
| `producer_table.hpp` | `ProducerTable`, `ProducerRecord`, `LostInstance` |
| `worker_part_runner.hpp` | `WorkerPartRunner` |
| `sink_part_end.hpp` | `SinkPartEnd` |

## worker_directory.hpp

### Facts per worker

The directory keeps one `NodeFacts` (name, operating system, labels, devices) per worker name,
copied from the worker's `HELLO` once `accept_proof()` returns `Accepted`; a `HELLO` from a peer
that has not proved the secret replaces nothing. A worker that reconnects under the same name
replaces that entry with the facts of its new `HELLO`. The entry is keyed by name, so it outlives
the peer: `remove_peer()` erases the session and keeps the facts. Entries are replaced in place and
never erased, so a pointer to one stays valid, and the map grows by one entry per distinct name
that ever registered. Two live workers with one name share one entry.

`pick()` sets `WorkerLoad::facts` to that entry for each worker it offers. Every change to an
entry happens under the directory's mutex, which `pick()` also holds across
`OffloadPolicy::pick_worker()`, so the facts cannot change while a policy reads them.

### pick_target

`pick_target(target, operation)` serves a rule instead of the policy. Under the mutex it walks the
alive workers by rising id and takes the first whose facts match the target's machine part
(`machine_matches()` of `placement`), that registered the kernel of `operation`, and on which the
device part picks a device (`pick_device()`). With room, its inflight count rises and the answer
is `Picked` with the worker and the device. When every match is at its `max_jobs` the answer is
`Busy`; with no match, or a closed directory, `Absent`.

## worker_executor_source.hpp and device_profile_wire.hpp

`WorkerExecutorSource` lists every device of every alive worker that still runs parts as a
`PartitionDevice` reached through a link. The executor is `WorkerDevice{worker id, device key}`.
The link is a `MeasuredLink` of half the worker's round trip and its measured output bandwidth,
or 1 Gbit/s before any transfer measured it. Cluster::attach installs it on the partition
sessions and clears it on release.

A worker reports each device's static profile in HELLO. `profile_of()` turns it back into a
`DeviceProfile`. A worker that reports none gets `default_profile()` of the device's kind and
memory. `WorkerDirectory::refuse_parts()` stops listing a worker's devices for the rest of its
session, and `runs_parts()` answers whether a worker is registered, alive and not refused.

## worker_part_runner.hpp

`WorkerPartRunner` is the engine's `RemotePartRunner`: the scheduler's `dispatch_split()` hands it
every part placed on a `WorkerDevice`. `run()` first adds a share to the node's `SplitProgress` and
takes a node reference. It then builds the part's `TASK_DISPATCH`: the part's range, the split's
operation and parameters, each operand the split writes as an output with the `ByteRuns`
`region_of(part)` gives, every other operand as a whole input. It declares the part to
`BufferExchange` with the node's join device as the landing device, inserts it in `PendingTasks`
with a `PartReturn` that names its `SinkPartEnd`, and sends it. The answer is always a counted start. A part it cannot send (the
worker is gone or refused parts, an operand is not shared, the node has no join device, the send or
the insert failed) is handed back at once through `PartSink::rerun_part()` and runs on this machine.
`join()` is refused: a fold runs on this machine. `SinkPartEnd` (`sink_part_end.hpp`) is the
`PartEnd` of `pending_tasks` over the bound `PartSink`: `complete()` calls `complete_part()`,
`rerun()` calls `rerun_part()`. `Cluster::attach` installs the coordinator's
runner with `RuntimeContext::install_remote_parts()` and removes it on release.

## offload_dispatcher.hpp

### prepare

`prepare()` decides each node of a compiled graph and stores an `OffloadHandles` payload
(`offload_handles.hpp`) on a fixed-buffer node.

| Node | `offloadable` | Payload |
| --- | --- | --- |
| op-tagged, an alive worker has the kernel or the winning rule names another machine, every buffer shared | true | input handles, then output handles |
| op-tagged, supported, every buffer shared, two writes name one buffer | false | the handles of the shared buffers it writes |
| any other node that writes a shared buffer | false | the handles of the shared buffers it writes |
| any other node | false | none, and no `OffloadState` is created for it |
| double-buffered (`live_reads` or `live_writes` set) | true when tagged, supported, every live handle is a shared buffer and no two live writes name one buffer | none |

A dispatch raises the version of each output once. A buffer listed twice among the outputs would
leave with two versions, and the output fence would refuse the chunks of one of them, so such a
node runs locally. The same buffer as an input and as an output is one write and may leave.

`prepare()` takes the rule set the compile resolved the nodes against and stores it in the
`OffloadState::rules` of each node that has an offload state; a node's
`TaskMetadata::placement_rule` is a position in that set, and `try_offload()` resolves it there.
The dispatcher keeps no rule set of its own, so two plans compiled under different sets and run in
turn each place their nodes by their own set. The copy is made once per node at `prepare()`; a
replay reads it through the offload state `try_offload()` loads anyway, with no reference count
touched. A node whose rule names another machine is offloadable with no worker alive yet, so its
rule can wait for one. Such a node that cannot travel (it names no operation, a buffer it touches
is not shared, or two of its writes name one buffer) is made offloadable as well, with the cause
in `OffloadHandles::unreachable`, so the scheduler offers it and `try_offload()` applies the
rule's absent policy. Each `prepare()` lets every rule and cause log its fallback WARN once more.

One WARN per call names how many op-tagged nodes without such a rule stay local, how many for
each of the three reasons (no live worker for the op, buffer not shared, buffer written twice) and the first
operation id.

### try_offload

The steps run in this order, and no lock is held across two of them.

1. Decline when the node has no `OffloadState` or when its `LateBindings::enabled` is false. A node
   whose winning rule names another machine and that `prepare()` marked unreachable, or whose
   `attempts` has reached `K_MAXIMUM_OFFLOAD_ATTEMPTS`, goes to
   `RulePlacement::decide_unreachable()`: `FailRun` reaches the sink, `RunLocally` declines. Any
   other node at the cap declines. `offloadable` is not cleared.
2. Shared-buffers lock: a fixed-buffer node refreshes the versions of its stored handles, a
   double-buffered node resolves the wire handles of its live lists. A node whose buffer is not
   shared any more declines, or, under a rule naming another machine, goes to
   `decide_unreachable()` with `NotShared`.
3. The decision, a `PlacementDecision`. A node with a winning rule asks `RulePlacement::decide()`;
   any other node asks `WorkerDirectory::pick()` under the directory lock, and its answer becomes
   `RunOnWorker` on device 0 or `RunLocally`.
4. `RunLocally` declines. `WaitForTarget` hands the node to `HeldNodes::hold()` and answers
   true; a hold refused as `Stale` goes back to step 3. `FailRun` hands the node and the error to
   `OffloadSink::fail()` and answers true (see "Fail" below). `RunOnWorker` goes on.
5. `attempts` rises by one.
6. Shared-buffers lock: `bump()` on the outputs. The dispatch is encoded, with the decision's device in
   `TaskDispatchMessage::device_index`.
7. Pending lock: `PendingTasks::insert()`, with the rule's `deadline` when the decision carries
   one. From here the dispatcher does not read or write the node.
8. `Transport::send()`. On any status but `Queued` it calls `take()`; with the task back it
   lowers the worker's inflight count and returns false, without it a removal owns the node and
   the answer is true.

A `TaskDispatchMessage` declares what it sends and embeds no type of the engine: the task id,
the operation, a name of at most `K_MAX_DISPATCH_NAME_BYTES` bytes for the worker's log, the
parameters, at most `K_MAX_DISPATCH_PARAMETERS` for a whole node and
`K_MAX_PART_DISPATCH_PARAMETERS` for a part, then the input and the output handles. The three limits are constants of `wire_messages.hpp`, and encode() returns `TooLong`
for a message that breaks one. The dispatcher fills the message from the node: it cuts the name
to the limit and sends the parameters up to the last one that is not zero. The worker builds the
`NodeOptions` its kernel is handed from the same fields.

A frame header carries `K_PROTOCOL_VERSION`, which is 5. check_protocol_version() of
`wire_frame.hpp` turns a header of another version into `ErrorCode::ProtocolMismatch` with both
versions in its message, and that message is the text of the `REJECT` the receiver sends before
it closes the connection.

The live handles, the wire handles, the `TaskDispatchMessage` and the encoded payload live in one
thread-local scratch per pool thread, so the dispatcher's own code allocates nothing once the
scratch has grown. `PendingTasks::insert()` allocates the entry and its copy of the output handles,
and `Transport::send()` copies the payload into the peer's queue.

### Local completion

`complete_local()` returns after one null check for a node without an `OffloadState`. Otherwise it
sets `attempts` to 0 and bumps what the node wrote: the handles in `live_writes` for a
double-buffered node, the stored output handles for a fixed-buffer one. A fixed-buffer node whose
payload lists no output takes no lock. It then records the node in the `ProducerTable` as the
producer of each new version, held by the master. `dispatch()` records the dispatched node, its
task id and its worker as the producer of each output's bumped version before the pending table
owns the node.

## rule_placement.hpp

`RulePlacement::decide(rule, position, node, now)` places a node by the rule that won for it:

| Case | Decision |
| --- | --- |
| the rule's machine part matches the master's own `NodeFacts` (no machine part matches every machine) | `RunLocally` |
| `pick_target()` answers `Picked` | `RunOnWorker` with that worker, its device and the rule's `deadline` |
| `pick_target()` answers `Busy` | `WaitForTarget` with no end, whatever `if_absent` says: the target is present, and a pinned node stays on its machine |
| absent, `if_absent` is `Local` | `RunLocally` |
| absent, `Wait`, before the bound has passed since the node's first offer | `WaitForTarget` until first offer plus bound |
| absent, `Wait`, the bound has passed | `RunLocally` |
| absent, `Fail` | `FailRun` with `ErrorCode::InvalidState`, naming the rule (its name, else its position), the node and the target |

`InvalidState` and not `InvalidArgument`: the rule passed the checks of `PlacementRules::add()`,
and what fails is the state of the cluster, which lacks the worker. The master's facts are those of
`Runtime::topology()`, copied when the cluster attaches.

A `Wait` bound counts only while the target is absent: a busy target records no first offer.

`RulePlacement::decide_unreachable(rule, position, node, cause)` places a node its rule sends to
another machine that it cannot reach, for an `UnreachableCause`: `Untagged`, `NotShared`,
`WrittenTwice` or `OutOfAttempts`.

| `if_absent` | Decision |
| --- | --- |
| `Local` or `Wait` | `RunLocally` at once, since waiting cannot remove the cause; the first such decision for a rule and cause logs one WARN naming the rule, the node, the target and the cause, until `forget_warnings()` |
| `Fail` | `FailRun` naming the rule, the node, the target and the cause: `ErrorCode::InvalidArgument` for a node that cannot travel, `InvalidState` for one out of attempts |

### Fail

`try_offload()` passes a `FailRun`'s node and error to `OffloadSink::fail()`, which the
coordinator's `bind()` hands to the dispatcher. The scheduler records the error in the run's
`RunOutcome` and completes the node unrun, so the run skips the rest and returns the error. A
dispatcher no sink was bound to logs the error and runs the node on the master.

### Deadline

A rule's `deadline` travels in `RunOnWorker` to `PendingTasks::insert()`, which measures that task
against it in place of the cluster's `task_deadline`. The monitor's period still follows the
cluster's timeouts, so a rule deadline shorter than a quarter of the period is applied up to one
period late.

## held_nodes.hpp

`HeldNodes` owns the nodes a rule holds, for an absent target until its `Wait` bound or for a
busy one until a slot frees, with the end of each wait, and the time of each
waiting node's first offer, so a bound is measured from the first offer however often the node is
offered again. A node leaves through one of three calls, and the caller passes it to
`OffloadSink::resubmit()`, which offers it to `try_offload()` again:

| Call | Caller | When |
| --- | --- | --- |
| `take_all()` | the coordinator's `PROOF` handler, its `TASK_RESULT` handler, every resubmit of taken tasks, the monitor after a reap | a worker registered, freed a slot or left |
| `take_expired()` | the cluster monitor | a wait ended; the next decision is `RunLocally` |
| `drain()` | `DistributedCoordinator::stop()` | after `close()`, which refuses every later hold |

`take_all()` counts its calls in `releases()`. The dispatcher reads the count before it decides
and passes it to `hold()`, which refuses the node as `Stale` when a `take_all()` ran in between,
so a release that comes between a decision and its hold is not lost; the dispatcher decides again.
Every re-offer goes to every held node, which costs one decision per held node per release.

`earliest()` reads an atomic, so the coordinator can wake the monitor for the end of a new wait
without a lock. The dispatcher forgets a node's first offer once its rule places it anywhere but in
a wait.

## task_resubmission.hpp

`resubmit_tasks()` is the one sequence that returns tasks `PendingTasks` handed out to the
scheduler: per task it bumps the outputs' versions in the `SharedBuffers`, forgets the task's
transfer progress in `BufferExchange`, lowers its worker's inflight count in the
`WorkerDirectory` and passes the node to `OffloadSink::resubmit()`. A task that runs a part bumps
nothing and goes to its `PartReturn`'s `PartEnd::rerun()` instead, which `SinkPartEnd` passes to
`PartSink::rerun_part()`. `reoffer_nodes()` passes the
nodes `HeldNodes` handed out to the same sink. Both catch what the sink throws, log it under the
module's category and release the node; `reoffer_nodes()` first makes `HeldNodes` forget the node's
first offer, so a plan rearmed later that reuses the address starts a new wait. The cluster monitor,
the reader thread and `DistributedCoordinator::stop()` call them.

`order_for_rebuild()` moves the tasks that produced lost instances to the front of a lost worker's
tasks, in the handle order of the lost list and each once; the other tasks keep their order. It
returns how many lost instances have no producer among the tasks, because another removal took
that task first and returns it itself.

## handle_ownership.hpp

Each `GlobalHandle` has one owner, the machine that minted it, read from the handle's `machine`
field. `classify_ownership(handle, local_machine)` answers `Owned` for a handle whose machine is
`local_machine`, `Foreign` for a handle of another machine and `Null` for the null handle. It is a
pure function: no table, no lock. The master runs for `K_MASTER_MACHINE` (0, the machine field every
handle the residency directory mints carries). `DistributedCoordinator::share()` shares only an
owned handle; a foreign one is refused with a WARN, so no node that reads or writes it is offloaded
and it stays with its owner.

## producer_table.hpp

`ProducerTable` keeps, per handle, the node that wrote its current version, the task id of a remote
write, the version and the holder: the worker that alone has the version whole, or peer 0 for the
master. A record of an older version never replaces a newer one.

| Call | Caller | Effect |
| --- | --- | --- |
| `record_remote()` | `OffloadDispatcher::dispatch()` | the worker holds the bumped versions of the outputs |
| `record_local()` | `OffloadDispatcher::complete_local()` | the master holds the versions the node wrote |
| `settle()` | the coordinator's `TASK_RESULT` handler, on a whole result | the master holds the outputs of that task and version |
| `lose()` | the coordinator, when it retires a worker | returns each version that worker alone held, in handle order, and names the master as holder |
| `forget()` | the coordinator, when a handle retires | the handle has no record |

When a worker dies mid-run, the coordinator takes its pending tasks and its lost instances, puts
the producers of the lost instances first with `order_for_rebuild()` and returns the tasks through
`resubmit_tasks()`. Each producer runs again, on another worker or on the master, and writes its
output at a newer version, so the bytes equal a run the loss did not touch: the plan is
deterministic. An output chunk the dead worker wrote before it died is overwritten by the rerun.

