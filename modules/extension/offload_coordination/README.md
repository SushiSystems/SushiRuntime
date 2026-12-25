# offload_coordination

The module holds the master's side of an offload: who its workers are and whether they live, which
nodes may leave, where each one goes, the frames that move its bytes, and what becomes of it when
its worker answers or is lost. It is an internal module: its headers reach the modules that name it
and the tests, and are never installed. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

It depends on `core`, `handle`, `log`, `machine`, `placement`, `api`, `task`, `device_profile`,
`partition_session`, `transport`, `wire`, `cluster_load` and `pending_tasks`, and its sources on
`region`, `partitioning`, `buffer_exchange` and `frame_transport`.

## Public entry points

| Header | Holds |
| --- | --- |
| `worker_directory.hpp` | `WorkerDirectory`, `PeerStanding`, `RemovedPeer`, `WorkerIdentity`, `WorkerDeviceEntry` |
| `worker_admission.hpp` | `WorkerAdmission`, `SessionTerms`, `SessionTermsSource` |
| `refused_connections.hpp` | `RefusedConnections`, `RefusedConnectionStatistics` |
| `peer_departure.hpp` | `PeerDeparture`, `PeerDepartureStatistics` |
| `worker_chooser.hpp` | `WorkerChooser`, `WorkerOffer` |
| `policy_pick.hpp` | `pick_by_policy()` |
| `target_pick.hpp` | `pick_by_target()`, `TargetPick`, `TargetStatus` |
| `device_pick.hpp` | `pick_by_device()` |
| `offload_marker.hpp` | `OffloadMarker` |
| `offload_handles.hpp` | `OffloadHandles`, `UnreachableCause` |
| `offload_dispatcher.hpp` | `OffloadDispatcher`, `OffloadDispatcherStatistics` |
| `offload_attempts.hpp` | `K_MAXIMUM_OFFLOAD_ATTEMPTS`, `clear_attempts()` |
| `rule_placement.hpp` | `RulePlacement` |
| `held_nodes.hpp` | `HeldNodes` |
| `current_handles.hpp` | `CurrentHandles` |
| `node_sender.hpp` | `NodeSender` |
| `task_sender.hpp` | `TaskSender`, `OutgoingTask`, `TaskSendStatus` |
| `task_description.hpp` | `describe_task()` |
| `worker_executor_source.hpp` | `WorkerExecutorSource` |
| `device_profile_wire.hpp` | `profile_of()`, `reported_profile()` |
| `worker_part_runner.hpp` | `WorkerPartRunner` |
| `sink_part_end.hpp` | `SinkPartEnd` |
| `transfer_frames.hpp` | `TransferFrames` |
| `result_settler.hpp` | `ResultSettler` |
| `local_completion.hpp` | `LocalCompletion` |
| `node_return.hpp` | `NodeReturn` |
| `rebuild_order.hpp` | `order_for_rebuild()` |
| `buffer_sharing.hpp` | `BufferSharing` |
| `handle_ownership.hpp` | `classify_ownership()`, `OwnershipStatus`, `K_MASTER_MACHINE` |
| `producer_table.hpp` | `ProducerTable`, `ProducerRecord`, `LostInstance` |

Each class is one step of an offload, built over the bricks it calls, which outlive it.
`DistributedCoordinator` of `distributed` composes them. A class that keeps state keeps it under its
own mutex and calls no other brick while it holds it; the one exception is
`WorkerDirectory::take_slot()`, which calls a `WorkerChooser`.

## worker_directory.hpp

The directory keeps one session per peer, which has proved the secret already. `add_peer()` opens it,
`register_worker()` turns the peer into a worker with the `Wire::WorkerRegistration` of its `REGISTER`,
`open_worker()` lets it take tasks, and `remove_peer()` erases it. A registered worker that is not open is
not alive, so no chooser sees it and `wait_for_workers()` does not count it. `standing()` answers `Unknown`, `Connected` or `Registered`, and
`take_unregistered()` lists each peer once that stayed `Connected` past a limit. `list_peers()` names
every peer, worker or not, and `wait_until_empty()` blocks until the last one is removed or a time has
passed. Both also work on a closed directory, since a master that leaves sends its peers away after the
close.

### Facts per worker

A worker's name, operating system, labels, devices, profiles, kernels, `max_jobs` and cache budget
are in the registration of its session. They belong to the connection: two live workers with one
name keep their own, and a worker that reconnects brings new ones. `WorkerLoad::facts` points into
the session for the length of a `WorkerChooser::choose()` call, under the mutex, so the facts cannot
change while a policy reads them.

### Slots

A worker queues at most `max_jobs` dispatches and drops the ones above that without an answer, so the
directory counts everything that is out on it. `take_slot()` shows a `WorkerChooser` the alive
workers by rising id and counts one task or part on the one it names; a worker at its `max_jobs` is
never counted, even when the chooser names it. `free_slot()` gives the slot back once, when the task
or part has ended or did not leave.

## worker_admission.hpp

`WorkerAdmission` takes a peer the transport has reported to a registered worker. `expect()` opens its
session. `admit()` takes its `REGISTER`: it registers the worker, sends `WELCOME` with the session's
terms, lets the worker take tasks and offers the held nodes to it. The order matters: a worker ignores a
`TASK_DISPATCH` that reaches it before its `WELCOME`, and the master would take that task back only after
the liveness timeout. A `REGISTER` of a worker that is registered already means its
`WELCOME` was lost, so the same `WELCOME` goes out again and nothing else changes. A peer the directory
has forgotten meanwhile registers nobody.

`admits()` is the gate of the master's receive path: `REGISTER` and `GOODBYE` pass for a known peer,
every other type only for a registered worker, and the rest is dropped unread.

## refused_connections.hpp

`RefusedConnections` takes each `PeerRefusal` of the transport, a connection that never became a peer. It
counts the wrong proofs and the other versions, and writes one WARN with the address and the cause.
Anyone who reaches the port can cause refusals, so a cause that wrote a line in the last 10 s writes
none, and its next line says how many it left out. The spacing is kept per cause, so a flood of silent
connections cannot hide a wrong secret file.

## worker_chooser.hpp and the picks

`WorkerChooser` is the port `take_slot()` asks, and each way to choose is one implementation in the
source of its function. A `WorkerOffer` shows an alive worker's load, its operations, its `max_jobs`
and whether it is given parts.

| Function | Chooses for | How |
| --- | --- | --- |
| `pick_by_policy()` | a node no rule places | asks the `OffloadPolicy`, which sees only the workers with room and a kernel for the operation, and is not asked when there is none |
| `pick_by_target()` | a node a rule sends | takes the first worker whose facts match the machine part (`machine_matches()` of `placement`), that has the kernel, and on which `pick_device()` finds the device part |
| `pick_by_device()` | a part a plan placed on a `WorkerDevice` | takes the named worker when it still runs parts, has room and lists a device of that key |

`pick_by_target()` answers `Picked` with the worker and the device, `Busy` when every match is at its
`max_jobs`, and `Absent` with no match. A worker whose `max_jobs` is 0 matches no target: it never
frees a slot, so a node held for one would wait as long as that worker lives.

## worker_executor_source.hpp and device_profile_wire.hpp

`WorkerExecutorSource` lists every device of every alive worker that still runs parts as a
`PartitionDevice` reached through a link. The executor is `WorkerDevice{worker id, device key}`.
The link is a `MeasuredLink` of half the worker's round trip and its measured output bandwidth,
or 1 Gbit/s before any transfer measured it. `Cluster::attach` installs it on the partition
sessions and clears it on release.

`knows()` asks `SharedBuffers`: a worker can pull a buffer only while it is shared, and a part's
dispatch names every buffer of its kernel. A plan therefore keeps the parts of a node over any other
buffer on this machine. `generation()` is `WorkerDirectory::device_generation()`, which rises when a
worker registers, stops being alive or refuses parts, so a graph planned before that is planned
again.

A worker reports each device's static profile in `REGISTER`. `profile_of()` turns it back into a
`DeviceProfile`. A worker that reports none gets `default_profile()` of the device's kind and
memory. `WorkerDirectory::refuse_parts()` stops listing and picking a worker's devices for the rest of
its session.

## worker_part_runner.hpp

`WorkerPartRunner` is the engine's `RemotePartRunner`: the scheduler's `dispatch_split()` hands it
every part placed on a `WorkerDevice`. `run()` first adds a share to the node's `SplitProgress`,
takes a node reference and has `pick_by_device()` count the part on its worker. It then builds the
part's `TASK_DISPATCH`: the part's range, the split's operation and parameters, each operand the split
writes as an output with the `ByteRuns` `region_of(part)` gives, every other operand as a whole
input. An operand the split both reads and writes is an input as well, after all others, so the
worker starts from the bytes it holds.

The runner sends the part through `TaskSender`, with the node's join device and a `PartReturn` that
names its `SinkPartEnd`. The answer is always a counted start. A part it cannot send (the worker is
gone, refused parts or has no free slot, an operand is not shared or has no live instance, the node
has no join device, or the send was refused) is handed back at once through `PartSink::rerun_part()`
and runs on this machine; a slot it took goes back through `NodeReturn::return_slot()`. `join()` is
refused: a fold runs on this machine. `SinkPartEnd` (`sink_part_end.hpp`) is the `PartEnd` of
`pending_tasks` over the bound `PartSink`: `complete()` calls `complete_part()`, `rerun()` calls
`rerun_part()` and `fail()` calls `fail_part()`. `Cluster::attach` installs the coordinator's runner
with `RuntimeContext::install_remote_parts()` and removes it on release.

## offload_marker.hpp

`OffloadMarker::mark()` is the body of the seam's `prepare()`. It decides each node of a compiled
graph and stores an `OffloadHandles` payload (`offload_handles.hpp`) on a fixed-buffer node.

| Node | `offloadable` | Payload |
| --- | --- | --- |
| op-tagged, an alive worker has the kernel or the winning rule names another machine, every buffer shared | true | input handles, then output handles |
| op-tagged, supported, every buffer shared, two writes name one buffer | false | the handles of the shared buffers it writes |
| op-tagged, supported, every buffer shared, a write names a window that leaves bytes of its buffer out | false | the handles of the shared buffers it writes |
| op-tagged and cut into parts by the plan (`placed_split` is set) | false | the handles of the shared buffers it writes |
| any other node that writes a shared buffer | false | the handles of the shared buffers it writes |
| any other node | false | none, and no `OffloadState` is created for it |
| double-buffered (`live_reads` or `live_writes` set) | true when tagged, supported, every live handle is a shared buffer, no two live writes name one buffer and no write leaves bytes of its buffer out | none |

The reasons a node stays are the rows of `K_STAY_REASONS`, one function each, asked in order; the
first that applies is the node's.

A dispatch raises the version of each output once. A buffer listed twice among the outputs would
leave with two versions, and the output fence would refuse the chunks of one of them, so such a
node runs locally. The same buffer as an input and as an output is one write and may leave. The parts
of a cut node are placed one by one, on workers' devices too, so the node itself never leaves whole.

A worker sends every output back whole. The bytes outside the window a node writes are unset in the
worker's copy, and on the master another node may be writing them at that moment, so a node that
writes a window runs on the master. A region that names every byte of its buffer is no window.

`mark()` takes the rule set the compile resolved the nodes against and stores it in the
`OffloadState::rules` of each node that has an offload state; a node's
`TaskMetadata::placement_rule` is a position in that set, and `try_offload()` resolves it there. No
brick keeps a rule set of its own, so two plans compiled under different sets and run in turn each
place their nodes by their own set. The copy is made once per node here; a replay reads it through the
offload state `try_offload()` loads anyway, with no reference count touched. A node whose rule names
another machine is offloadable with no worker alive yet, so its rule can wait for one. Such a node
that cannot travel (it names no operation, a buffer it touches is not shared, two of its writes name
one buffer, one writes a window, or the plan cut it) is made offloadable as well, with the cause in
`OffloadHandles::unreachable`, so the scheduler offers it and `try_offload()` applies the rule's absent
policy. Each `mark()` lets every rule and cause log its fallback WARN once more.

One WARN per call names how many op-tagged nodes without such a rule stay local, how many for
each of the four reasons (no live worker for the op, buffer not shared, buffer written twice, buffer
written in part) and the first operation id.

## offload_dispatcher.hpp

`OffloadDispatcher::try_offload()` asks a node's rule or the policy where the node goes and carries the
answer out. The steps run in this order, and no lock is held across two of them.

1. It declines a node with no `OffloadState` and one whose `LateBindings::enabled` is false. Then it
   keeps a node here that `mark()` found unreachable, that iterates a window this step set
   (`LateBindings` with a base, a count below the baked width, or a device slot for either), or whose
   `attempts` has reached `K_MAXIMUM_OFFLOAD_ATTEMPTS`. A node with no rule naming another machine
   declines; one with such a rule goes to `RulePlacement::decide_unreachable()`, where `FailRun`
   reaches the sink and `RunLocally` declines. `offloadable` is not cleared. A dispatch carries no
   window, so a worker would compute the whole width.
2. `CurrentHandles::read()` takes the shared-buffers lock once: a fixed-buffer node refreshes the
   versions of its stored handles, a double-buffered node resolves the handles of its live lists. A
   node whose buffer is not shared any more is kept here in the same way, with `NotShared`.
3. The decision, a `PlacementDecision`. A node with a winning rule asks `RulePlacement::decide()`;
   any other node asks `pick_by_policy()`, and its answer becomes `RunOnWorker` on device 0 or
   `RunLocally`.
4. `RunLocally` declines. `WaitForTarget` hands the node to `HeldNodes::hold()` and answers true; a
   hold refused as `Stale` goes back to step 3. `FailRun` hands the node and the error to
   `NodeReturn::fail()` and answers true (see "Fail" below). `RunOnWorker` goes to
   `NodeSender::send()`; when the node does not leave, its slot goes back through
   `NodeReturn::return_slot()` and the call declines. That also offers the held nodes again: one of
   them may have found the worker busy because of that slot alone, and no result will come that would
   wake it.

## node_sender.hpp and task_sender.hpp

`NodeSender` turns a whole node into a `TASK_DISPATCH`.

1. It names the device of this machine the node would run on: the one its first dispatch here chose,
   else `placement_of()` over the `PlacementMemory`. The node's bytes are read from and written to the
   instances on that device. A node this machine would refuse to place does not leave, and the local
   run names the cause.
2. `attempts` rises by one.
3. `SharedBuffers::bump()` raises the version of each output.
4. It fills the message, with the decision's device in `TaskDispatchMessage::device_index`, and records
   the node, its task id and its worker in the `ProducerTable` as the producer of each new version.
5. `TaskSender` sends it.

`TaskSender` serves whole nodes and parts alike. It encodes the message, opens the transfers with
`BufferExchange::open_task()`, so a pull that comes back at once finds its task, enters the node with
`PendingTasks::insert()` and the rule's `deadline`, and calls `Transport::send()`. From `insert()` on
the pending table owns the node and nothing here reads or writes it. `Refused` means nothing is out and
the caller owns the node: the message did not encode, a buffer has no live instance, or the frame was
not queued and `take()` returned the task. `TakenBack` means the frame was not queued but another
removal had taken the task first and returns it itself.

A `TaskDispatchMessage` declares what it sends and embeds no type of the engine: the task id, the
operation, a name of at most `K_MAX_DISPATCH_NAME_BYTES` bytes for the worker's log, the parameters,
at most `K_MAX_DISPATCH_PARAMETERS` for a whole node and `K_MAX_PART_DISPATCH_PARAMETERS` for a
part, then the input and the output handles. The three limits are constants of `wire_messages.hpp`,
and `encode()` returns `TooLong` for a message that breaks one. The sender cuts the name to the limit
and sends the parameters up to the last one that is not zero. The worker builds the `NodeOptions` its
kernel is handed from the same fields with `describe_task()`.

The current handles, the message and the encoded payload are each one thread-local object per pool
thread, so a dispatch allocates nothing in this module once they have grown.
`BufferExchange::open_task()` allocates the task's route, `PendingTasks::insert()` the entry and its
copy of the output handles, and `Transport::send()` copies the payload into the peer's queue.

## transfer_frames.hpp

`TransferFrames` takes the three frames that move buffer bytes on the master. `serve()` streams the
version a `BUFFER_REQUEST` names. `land()` applies an output chunk: one whose task is not pending on
that worker is refused before a byte is copied and counted in `fenced_chunks()`, one that cannot belong
to its output closes the worker as malformed, and each one that arrives measures the worker's
bandwidth. `abandon()` ends the transfers of a task whose worker sent `BUFFER_ABORT` for the version
the task writes, so the task's result runs it again. A pull and a chunk that is not refused restart the
deadline of the worker's tasks.

## result_settler.hpp

`ResultSettler::settle()` takes the task a `TASK_RESULT` names out of the pending table and settles it
by what `BufferExchange::finish_task()` found:

| End | What happens |
| --- | --- |
| `Whole` | the slot is freed, the producer table names the master as holder, and the node completes through `NodeReturn::complete()`; a part goes to `PartEnd::complete()` |
| `Incomplete`, and every result that is not `Succeeded` | the task goes back through `NodeReturn::resubmit()`; a worker that answered `PartUnsupported` gets no more parts |
| `Torn` | the run ends with `ErrorCode::DeviceLost` |

A torn result comes from a device that refused a copy while the result was being written into a buffer
the task also reads, so the buffer holds old and new bytes and a rerun would start from the mix. The
settler completes the node as a local one, which raises the output past the version the worker holds, so
no later task finds a copy there that differs from the master's. The error names the node, and a part
goes to `PartEnd::fail()`.

A whole or torn end offers the held nodes to the freed slot; a resubmit does so itself.

## local_completion.hpp

`LocalCompletion::complete()` returns after one null check for a node without an `OffloadState`.
Otherwise it sets `attempts` to 0 and raises the version of what the node wrote: the handles in
`live_writes` for a double-buffered node, the stored output handles for a fixed-buffer one. A
fixed-buffer node whose payload lists no output takes no lock. It then records the node in the
`ProducerTable` as the producer of each new version, held by the master.

## rule_placement.hpp

`RulePlacement::decide(rule, position, node, now)` places a node by the rule that won for it:

| Case | Decision |
| --- | --- |
| the rule names the master: its machine part matches the master's `NodeFacts` (no machine part matches every machine) and its device part picks a device there | `RunLocally` |
| `pick_by_target()` answers `Picked` | `RunOnWorker` with that worker, its device and the rule's `deadline` |
| `pick_by_target()` answers `Busy` | `WaitForTarget` with no end, whatever `if_absent` says: the target is present, and a pinned node stays on its machine |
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
`WrittenTwice`, `WrittenInPart`, `LateWindow`, `Split` or `OutOfAttempts`.

| `if_absent` | Decision |
| --- | --- |
| `Local` or `Wait` | `RunLocally` at once, since waiting cannot remove the cause; the first such decision for a rule and cause logs one WARN naming the rule, the node, the target and the cause, until `forget_warnings()` |
| `Fail` | `FailRun` naming the rule, the node, the target and the cause: `ErrorCode::InvalidArgument` for a node that cannot travel, `InvalidState` for one out of attempts |

### Fail

`try_offload()` passes a `FailRun`'s node and error to `NodeReturn::fail()`, which clears the node's
`attempts` and hands both to `OffloadSink::fail()`. The scheduler records the error in the run's
`RunOutcome` and completes the node unrun, so the run skips the rest and returns the error. With no
sink bound the dispatcher logs the error and the node runs on the master.

### Deadline

A rule's `deadline` travels in `RunOnWorker` to `PendingTasks::insert()`, which measures that task
against it in place of the cluster's `task_deadline`. `PendingTasks::earliest_deadline()` ends the
cluster monitor's wait, so a deadline shorter than the monitor's period is applied when it passes.

## held_nodes.hpp

`HeldNodes` owns the nodes a rule holds, for an absent target until its `Wait` bound or for a
busy one until a slot frees, with the end of each wait, and the time of each
waiting node's first offer, so a bound is measured from the first offer however often the node is
offered again. A node leaves through one of three calls, and the caller passes it to
`OffloadSink::resubmit()`, which offers it to `try_offload()` again:

| Call | Caller | When |
| --- | --- | --- |
| `take_all()` | `NodeReturn::offer_held()`, which a registration, a settled result, every resubmit of taken tasks and `return_slot()` call | a worker registered, freed a slot or left |
| `take_expired()` | the cluster monitor | a wait ended; the next decision is `RunLocally` |
| `drain()` | `DistributedCoordinator::stop()` | after `close()`, which refuses every later hold |

`take_all()` counts its calls in `releases()`. The dispatcher reads the count before it decides
and passes it to `hold()`, which refuses the node as `Stale` when a `take_all()` ran in between,
so a release that comes between a decision and its hold is not lost; the dispatcher decides again.
Every re-offer goes to every held node, which costs one decision per held node per release.

`earliest()` reads an atomic, so the coordinator can wake the monitor for the end of a new wait
without a lock. The dispatcher forgets a node's first offer once its rule places it anywhere but in
a wait.

## node_return.hpp and rebuild_order.hpp

`NodeReturn` holds the one `OffloadSink` pointer of the master, so every node the master took goes back
to the scheduler through it.

| Call | What it does |
| --- | --- |
| `resubmit()` | takes the tasks `PendingTasks` handed out; per whole task it ends the transfers with `BufferExchange::forget_task()`, raises the outputs' versions in the `SharedBuffers`, frees the worker's slot and passes the node to `OffloadSink::resubmit()` |
| `offer()` | passes the nodes `HeldNodes` handed out to the same sink |
| `offer_held()` | takes every held node and offers it again; every freed slot, new worker and lost worker calls it |
| `return_slot()` | frees the slot of a task or part that did not leave, then calls `offer_held()`; the dispatcher and the part runner do so on a pool thread, where `OffloadSink::resubmit()` only queues the node |
| `complete()`, `fail()` | clear the node's `attempts` and pass it to `complete_remote()` or `fail()` of the sink |

`forget_task()` waits for a chunk that is being copied, so nothing writes the buffers once the node may
run again. The raised version keeps the next run's result apart from the one the worker may have cached
before it was lost. A task that runs a part raises nothing and goes to its `PartReturn`'s
`PartEnd::rerun()` instead, which `SinkPartEnd` passes to `PartSink::rerun_part()`. `resubmit()` and
`offer()` catch what the sink throws, log it under the module's category and release the node; `offer()`
first makes `HeldNodes` forget the node's first offer, so a plan rearmed later that reuses the address
starts a new wait.

`order_for_rebuild()` moves the tasks that produced lost instances to the front of a lost worker's
tasks, in the handle order of the lost list and each once; the other tasks keep their order. It
returns how many lost instances have no producer among the tasks, because another removal took
that task first and returns it itself.

## peer_departure.hpp

`PeerDeparture` ends the session of a peer: `lost()` for a connection the transport reports gone,
`leave()` for a `GOODBYE`, `drop()` and `drop_malformed()` for a peer the master closes. Each forgets the
peer in the `WorkerDirectory`. For a worker it then takes its pending tasks, puts the producers of the
versions it alone held first and returns the tasks through `NodeReturn::resubmit()`. The directory
forgets a peer once, so of two calls for one peer the second does nothing and logs nothing. A worker
that leaves is logged at WARN with the reason and the number of tasks returned. A frame that does not
decode and one whose seal fails both count as closed for a malformed frame.

`dismiss_all()` is for a master that leaves: it says `GOODBYE` to every peer of the directory and waits
until each has closed its connection, with one WARN that counts those that stay past the limit.
`dismiss_if_leaving()` says it to a peer that connects meanwhile. From then on a peer that goes is
forgotten with one DEBUG. It is no worker lost, and its tasks stay in `PendingTasks`, which the
coordinator drains once the transport has stopped. The coordinator adds a peer to the directory and
then asks whether the master leaves, and `dismiss_all()` marks the leaving and then lists the peers, so
each peer gets its `GOODBYE` from one of the two.

## buffer_sharing.hpp and handle_ownership.hpp

Each `GlobalHandle` has one owner, the machine that minted it, read from the handle's `machine`
field. `classify_ownership(handle, local_machine)` answers `Owned` for a handle whose machine is
`local_machine`, `Foreign` for a handle of another machine and `Null` for the null handle. It is a
pure function: no table, no lock. The master runs for `K_MASTER_MACHINE` (0, the machine field every
handle the residency directory mints carries).

`BufferSharing::share()` shares only an owned handle; a foreign one is refused with a WARN, so no node
that reads or writes it is offloaded and it stays with its owner. `BufferSharing::retire()` withdraws a
buffer whose handle retires, forgets its producer and sends `BUFFER_RELEASE` to every alive worker. A
worker that does not get the frame drops the bytes when its cache budget asks for the room.

## producer_table.hpp

`ProducerTable` keeps, per handle, the node that wrote its current version, the task id of a remote
write, the version and the holder: the worker that alone has the version whole, or peer 0 for the
master. A record of an older version never replaces a newer one.

| Call | Caller | Effect |
| --- | --- | --- |
| `record_remote()` | `NodeSender::send()` | the worker holds the bumped versions of the outputs |
| `record_local()` | `LocalCompletion::complete()` | the master holds the versions the node wrote |
| `settle()` | `ResultSettler`, on a whole result | the master holds the outputs of that task and version |
| `lose()` | `PeerDeparture`, when a worker leaves | returns each version that worker alone held, in handle order, and names the master as holder |
| `forget()` | `BufferSharing::retire()` | the handle has no record |

When a worker dies mid-run, `PeerDeparture` takes its pending tasks and its lost instances, puts
the producers of the lost instances first with `order_for_rebuild()` and returns the tasks through
`NodeReturn::resubmit()`. Each producer runs again, on another worker or on the master, and writes its
output at a newer version, so the bytes equal a run the loss did not touch: the plan is
deterministic. An output chunk the dead worker wrote before it died is overwritten by the rerun.

