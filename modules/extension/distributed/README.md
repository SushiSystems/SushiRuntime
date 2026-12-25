# distributed

The master and worker layer that ships named kernels and buffer references across machines. It is
built only when the CMake option `SR_ENABLE_DISTRIBUTED` is on, which `sr build --distributed`
sets.

The module depends on `core`, `log`, `machine`, `api`, `handle`, `transport`, `cluster_load` and
`worker_types` through its headers. Its sources depend on `memory`, `device`, `task`, `coherence`,
`execution`, `region`, `context_access`, `partition_session` and the internal modules `wire`,
`link_security`, `network_socket`, `frame_transport`, `buffer_exchange`, `pending_tasks`,
`dispatch_deduplication`, `process_environment`, `offload_coordination`, `cluster_monitor`,
`master_link` and `dispatch_executor`, which hold the bricks the master and the worker are built from.

How to run a master and a worker is in
[`DISTRIBUTED_GUIDE.md`](../../../docs/guides/DISTRIBUTED_GUIDE.md); this page describes the code.
The tests are described in [the README of its tests](../../../tests/extension/distributed/README.md). The design is
[layered execution](../../../docs/design/LAYERED_EXECUTION/README.md).

## Public surface

Headers under `include/SushiRuntime/distributed/`. Everything is in `SushiRuntime::Distributed`.
The vocabulary of a link, `Endpoint`, `MessageType`, `BufferHandle` and `Transport`, is the public
module `transport`; the offload policy and the cluster's statistics are the public module
`cluster_load`. Both are installed with this one.

| Header | Declares |
| --- | --- |
| `distributed.hpp` | Nothing; it includes what a master or a worker program needs |
| `cluster.hpp` | `Cluster`, `ClusterOptions`, the chunk size limits |
| `shared_secret.hpp` | `SharedSecret` |
| `buffer_view.hpp` | `BufferView`, from the `worker_types` module |
| `tcp_transport.hpp` | `TCPTransport`, `TCPMasterOptions`, `TCPWorkerOptions` |
| `kernel_registry.hpp` | `KernelRegistry` and its `Kernel` form, from the `worker_types` module |
| `worker_agent.hpp` | `WorkerAgent`, `WorkerAgentOptions` (with `own_threads` and a `clock` to inject), `WorkerEnd` |
| `worker_statistics.hpp` | `WorkerStatistics`, from the `worker_types` module |
| `worker_main.hpp` | `run_worker()`, `WorkerOptions`, `WorkerExitCode` |
| `worker_options_parser.hpp` | `parse_worker_options()`, `WorkerOptionsResult`, `WorkerOptionsStatus`, `EnvironmentReader` |
| `registered_task.hpp` | `record_registered_task()` |

`MessageType` and `BufferHandle` are also reachable as `Wire::` names, which the
codec of `wire` uses.

`distributed.hpp` includes every header of the table except `worker_options_parser.hpp`, and the headers of `transport` and
`cluster_load` except `message_type.hpp`. The `_op` literal is no header of this module: it comes with
`core/operation_id.hpp`, which declares it in `SushiRuntime::Literals`. A worker program includes
`distributed.hpp` alone; a master includes it beside `SushiRuntime/sushiruntime.hpp`.

`KernelRegistry::register_kernel()` has one form, the one that takes
`span<const BufferView>`, so a generic
lambda registers without a cast. The last parameter of a kernel is a `const NodeOptions&`: the
name, the operation and the parameters of the task, valid during the call. A worker fills it from
the dispatch it received. The master fills it from the node's metadata through describe_task()
of `offload_coordination/task_description.hpp`, which sends the parameters up to the last one that is not
zero, and `OffloadPolicy::pick_worker()` is handed the same description of the task it places.

`record_registered_task(recorder, kernels, options, inputs, outputs)` records a task whose body
is the kernel registered for `options.operation`. A caller reaches the recorder through
`Graph::extend()` or `Region::extend()`, and the call returns the position of the rule, like
every recording member of `Recorder`. The node keeps its own copy of the kernel, the name, the
parameters and the two view lists, and hands the kernel the options as the caller gave them.

The registry decides what kind of node is recorded. A kernel of `register_kernel()` becomes a
`Recorder::task()`, which is handed the queue of its device. A kernel of `register_host_kernel()`
becomes a `Recorder::host()` node: it runs on a worker thread, several at once, needs no device in the
runtime and takes no turn on the thread `RuntimeConfig::submit_funnel` adds per device. Both kinds
leave for a worker under the same conditions.

The lists are `TaskBuffer`s: a `BufferView` the kernel is handed and the `GlobalHandle` the node's
region names. A buffer a `Cluster` shares must be named by the handle `Cluster::share()` took,
since the offload dispatcher looks the node's regions up by handle. A null handle borrows the
view's range through `Recorder::borrowed_region()`, which suits memory the caller allocated and never
shares. There is one entry point, so a caller with plain views wraps each as `TaskBuffer{view, GlobalHandle::null()}`.

```cpp
graph.extend([&](SushiRuntime::Recorder& recorder)
{
    SushiRuntime::Distributed::record_registered_task(recorder, *kernels, options, inputs, outputs);
});
```

The public headers include only headers of `api`, `core`, `transport`,
`cluster_load` and this module, and no signature in
them names an engine type: `Cluster::attach()` and `WorkerAgent` take a `Runtime&`, and
`record_registered_task()` a `Recorder&` and a `NodeOptions`. The tests of this module, the
offload benchmark and `worker_main.cpp` build a `Runtime` and run a `Graph`.

A `WorkerAgent` seals the registry in its constructor, before it reads the operations it sends in
`REGISTER` and before the exec thread exists, and `run_worker()` seals it on entry. From then on
`register_kernel()` stops the process through `SR_VERIFY`, because the exec thread reads the map
without a lock and the master was already told which operations the worker runs. An empty `Kernel`
stops it at any time: both are rules of the call, not conditions of the machine. A `Cluster` only keeps `ClusterOptions::kernels` alive and reads
nothing from it, so attach() does not seal it. A view a kernel receives is valid until the event
the kernel returned completes: the batch that runs the kernel holds the cache pins until its run
returns.

## cluster.hpp

### Cluster

Cluster::attach() is the way into the layer. It builds a master on a runtime, binds it to the
runtime's offload sink, starts it and its transport, then installs it as the runtime's
Internal::Graph::OffloadCoordinator and as the residency directory's retire observer, and returns a handle to its
knobs and counters. Until attach() runs, the runtime is a
single machine: no header of `api` or `execution` names a transport or a share, and a buffer is
shared through the handle attach() returns.

attach() takes a Runtime. It reaches the context through `Internal::ContextAccess` of the
`context_access` module in `cluster.cpp`, so the header names no engine type.

The transport holds the cluster's secret, so attach() neither takes nor sees one. When the transport
does not start, because the port is taken or because other machines can reach it and its secret is
empty, attach() installs nothing and returns `InvalidState` with the transport's
message; a cluster attached before stays installed and keeps working. That holds when the caller
passed the transport the earlier cluster runs on: the transport answers `AlreadyStarted`, and a
coordinator stops a transport only when its own `start()` call started it.

attach() returns `Result<Cluster>`. A null transport is a broken precondition and stops the
process. A host runtime (`Runtime::create_host()`) sends no node to a worker, so attach() returns
`Unsupported` for one. It then checks, in this order, that no run is in flight on the runtime
(`ExecutionEngine::run_in_progress()`), that `liveness_timeout` and `registration_timeout` are at
least 1 ms and that `chunk_bytes` lies between 4 KiB and 1 MiB less 64. Each refusal is logged and returned as `InvalidState` before
anything is built or stopped: the options come from files and the command line. The master's
session id is drawn next, and a platform with no random source returns `Unsupported`. A liveness or registration timeout of 0 would count every peer as
expired on the monitor's first pass; `task_deadline` is the one timing where 0 means no bound, and
`Cluster::liveness_timeout()` returns `InvalidState` for a value below 1 ms like attach() does. It then builds the
new master, binds it to `RuntimeContext::offload_sink()` and calls
DistributedCoordinator::start(). Only when that returns `TransportStatus::Ok` does it stop and remove the
coordinator the runtime held before, set the retire observer and install the new coordinator.
start() starts the transport, then the monitor, and logs
`distributed master listening on 127.0.0.1:7000, protocol v7`; the TCP transport has logged
`listening on 127.0.0.1:7000, authentication off` before it. The endpoint is
the message of the `TransportResult` the transport's `start()` returned: the bound `address:port`
for TCP, so a bind to port 0 shows the port the OS chose, and `in-process` for a fabric.

When the directory retires a handle, the master unshares that handle's buffer with
`SharedBuffers::unshare()` and sends `BUFFER_RELEASE` to each alive worker. A handle that was never
shared sends nothing. The call runs on the thread that retired the handle, once per handle.

The handle is a view. Copies name the same master and destroying one changes nothing. The class
declares no move, so `std::move` of a handle copies it and the source stays usable. attach() is
`[[nodiscard]]`, so a caller that wants no handle says so with a cast to void. The runtime shares
ownership of the master, stops it when the runtime is destroyed and releases it after its engine
has shut down. A handle that outlives its runtime still reads the stopped master's counters.

`alive_workers()` returns `std::size_t` and `wait_for_workers()` takes one, like every other count
on the runtime's surface.

### detach

detach() stops the master, clears the directory's retire observer and removes the master from the
scheduler, in that order. Every graph compiled afterwards runs locally. detach() does nothing when
the runtime has already released the master, which covers a destroyed runtime and a second
attach() on the same runtime.

The scheduler reads the coordinator's address without a lock, so detach() does the last two steps
only when `ExecutionEngine::run_in_progress()` is false. During a run in flight it stops the
master and logs one WARN. Stopping returns every task still out on a worker to the scheduler, which
runs it on this machine, and the stopped master declines every later node of that run. The stopped
master stays installed until a detach() or an attach() after the run, or the runtime's
destruction, removes it. This is how a caller gives up on a cluster that stopped answering while
execute() waits on it; a worker that does not answer the master's `GOODBYE` holds the stop for up to
2 s ("Stop order").

Once the master is stopped, by detach() or by the runtime, every handle reports no worker:
`alive_workers()` is 0, `supports()` is false for every operation, `wait_for_workers()` returns
false whatever the count, and `statistics()` has both gauges at 0 and an empty worker list. The
counters keep their totals.

### bump_buffer and buffer_handle

Both name a buffer by its `GlobalHandle` and read the master's shared buffers. Offload bumps versions itself at dispatch and
at completion; bump_buffer() is for a write the runtime did not see, and for tests that need a
stale version.

### share

A buffer enters the shared buffers through Cluster::share(). It is opt-in: only a shared buffer can
cross to a worker, and the master stays authoritative for it. share(buffer) registers the
allocation of a `Buffer` and share(state) both fields of a `State`; the two fields keep their
handles for the State's lifetime, and the dispatcher follows which one is read at each step from
the live lists of the rule's node. An empty handle is skipped. A handle of `Shared`, `Device` or `Host`
residency can be shared, since `SharedBuffers` copies through the runtime's `HostAccess` and never
through an address. A `Planned` handle stops the process: the runtime may evict or move its memory
while a chunk is copied. share(handle, bytes) shares a buffer by a handle the caller holds, such as a
borrowed one.

Each handle form has two overloads to make chaining safe. The lvalue overload returns its
argument. The rvalue overload moves a temporary into the caller, so the allocation survives the
chain: `auto a = cluster.share(rt.buffer<float>(n).value());`

share() is a member of the extension and not of `Buffer`, and the engine's
Internal::Graph::OffloadCoordinator has no share: a runtime without this module names no share.

## tcp_transport.hpp

`TCPTransport::make_master(TCPMasterOptions)` and `make_worker(Endpoint, TCPWorkerOptions)` make
the two ends. Nothing is bound or connected until `start()`. The transport itself holds only its
`TransportLifecycle`: a `ConnectionOpener` puts connections into its `PeerTable`, `TCPAcceptor` on a
master and `TCPConnector` on a worker, and the table relays the events of every connection.

Both option structs hold the `SharedSecret` and the `handshake_timeout`, which bounds the time a
connection has to prove that secret. A secret is not copied, so neither are the options: they are moved
into the call. `check_handshake_terms()` is the one place that judges the two for either side: an empty
secret on an address that is no loopback address ends `start()` with `SecretMissing`, and a timeout
below 1 ms with `InvalidArgument`.

### The listening side

A master runs one accept thread, which waits at most 100 ms at a time on the listener and on every
connection that has proved nothing yet, so `stop()` takes up to that long. It also joins finished
connections. When the OS refuses to accept, the thread pauses 200 ms and logs a WARN for the first
failure and every tenth in a row. A master with no bind address, or with a cap of 0, does not start.

A new connection enters `UnprovedLinks`, which runs its handshake on the accept thread. It holds at most
`max_unproved_peers` (32) and ends each connection `handshake_timeout` after it was accepted, however
many bytes that one sends. One that arrives at a full set takes the place
`link_security/unproved_places.hpp` picks, the oldest of the address that holds the most, so one address
cannot keep the others out. Until its other end has proved the secret a connection has no `PeerID`, no
thread and no outbox. Its end is a `PeerRefusal`, which `on_peer_refused()` reports with the address and
the cause.

A proved connection becomes a `PeerConnection` with the keys of its handshake while fewer than
`max_peers` (64) are open. Above that the acceptor writes a sealed `REJECT(busy)` with a 250 ms bound,
shuts the socket and reports the refusal as `Busy`. The write is best effort: the worker may see only a
closed connection, and it tries again in both cases.

### The connecting side

A worker runs one connect thread. Each attempt resolves the master's host again and gives each
resolved address `attempt_timeout` (3 s). After a failure it waits `backoff_initial` (100 ms),
doubling up to `backoff_ceiling` (5 s), and logs `cannot reach master` at WARN for the first
attempt and every tenth. An open socket then runs a `WorkerHandshake` within `handshake_timeout`, and
only a master that has proved the secret becomes the worker's peer. `connect_timeout` bounds only the
time before the first connection. After a connection is lost the thread connects again while
`reconnect` is set; a connection that lasted at least `backoff_ceiling` starts the backoff over.

A master with another secret, one of another protocol version and a server that is no master give the
same answer at every attempt. A worker that never connected gives up at the first such answer. One that
connected before may have met a master that is being replaced, so it goes on and gives up when such
answers alone have filled 60 s. `ConnectSchedule` of `frame_transport` holds these rules, for this
transport and for the in-process one.

### Connections

Each connection is a `PeerConnection` with a reader thread, a writer thread and an `Outbox`
(4096 control frames by default). A write in which no byte leaves for `write_idle_timeout`
(5 s) ends the connection with `WriteStalled`. `Socket::shutdown()` ends a read or a write that
waits on another thread within 100 ms on every platform, which is what lets `stop()` and
`close()` end a connection whose peer has stopped answering. With a secret the writer seals each frame
through the connection's `FrameEncoder` and the reader opens it through its `FrameDecoder`. A frame that
does not open ends the connection with `BadSeal`, and no byte of it reaches a handler.

`statistics()` sums the byte counts of the open connections and of those that have left, under
the peer table's mutex.

## shared_secret.hpp, the handshake and the registration

`SharedSecret` owns the key bytes, wipes them when it dies and does not copy implicitly. A
secret holds 32 bytes to 1 MiB, read from a file byte for byte, or nothing. `from_environment()`
reads the file a variable names. No stream operator prints one.

| Step | Frame | Carries | Runs in |
| --- | --- | --- | --- |
| 1 | `HELLO`, worker to master | the worker's public key, 32 bytes drawn for this connection | the transport |
| 2 | `CHALLENGE`, master to worker | the master's public key, 32 bytes as well, and the master's proof | the transport |
| 3 | `PROOF`, worker to master | the worker's proof | the transport |
| 4 | `REGISTER`, worker to master | the build id, the node name, the operating system, the devices and their profiles, the labels, the operation ids, `max_jobs`, the cache budget | `MasterLink` |
| 5 | `WELCOME`, master to worker | the session id, the worker id, the liveness timeout, the ping interval, `chunk_bytes` | `WorkerAdmission` |

Steps 1 to 3 are the state machines of the `link_security` module, which both ends of a `TCPTransport`
run over their sockets. The worker checks the master's proof before it sends its own, so a worker with
another secret closes the connection at step 2: the master sees a connection that ended and counts no
wrong proof. With a secret every frame behind step 3 is encrypted and carries a tag, so what a worker
says of itself never crosses the network in the clear. Without one the proofs are made under an empty key
and the frames travel as they are, which `start()` allows only on a loopback address. The two transports
of one process, `InProcessFabric`, need no handshake and begin at step 4.
[`LINK_SECURITY.md`](../../../docs/design/LAYERED_EXECUTION/LINK_SECURITY.md) holds the design: the
proofs, the keys, the form of a sealed frame and what an attacker can and cannot do.

A peer that proved the secret is no worker until it has registered. `WorkerAdmission::admits()` passes
`REGISTER` and `GOODBYE` from any connected peer and every other type from a registered worker only. The
monitor closes a peer that has not registered within `ClusterOptions::registration_timeout` of its
connection.

## Bricks

The bricks a master and a worker are composed of. A header written with a folder is in the
internal module of that name; the others are private to this module, under `source/`. Each class
owns at most one mutex, holds it only inside its own
members and calls no other brick, no transport and no sink while holding it, so no lock order
exists to get wrong. Two exceptions are written on their classes. `WorkerDirectory::take_slot()` asks a
`WorkerChooser` under its mutex, and so the `OffloadPolicy` behind `pick_by_policy()`, which must not
call back. `BufferExchange`
holds the mutex of one task's route while `SharedBuffers` copies a chunk for that task, which is what
the end of the task waits on.

No brick constructs another. `DistributedCoordinator` builds the master's bricks and
`WorkerAgent` the worker's; `PeerConnection` holds its `Outbox` as a member, since the two have one
lifetime.

### Master

| Header | Class | Owns | Runs on |
| --- | --- | --- | --- |
| `buffer_exchange/shared_buffers.hpp` | `SharedBuffers` | versions of the shared buffers by handle; the only copies of master buffer bytes | caller's thread; `read()` on a peer writer, `write()` on a peer reader |
| `offload_coordination/worker_directory.hpp` | `WorkerDirectory` | one session per peer: its standing, what it registered with, its liveness, its slots; the alive count | caller's thread |
| `offload_coordination/worker_admission.hpp` | `WorkerAdmission` | the way of a peer from its connection to `WELCOME`, and which frames pass on it | reader thread |
| `offload_coordination/refused_connections.hpp` | `RefusedConnections` | the count and the log line of each connection that never became a peer | the transport's service thread |
| `offload_coordination/peer_departure.hpp` | `PeerDeparture` | the end of a peer's session, whatever ends it; two counters | reader thread, the caller of a close |
| `pending_tasks/pending_tasks.hpp` | `PendingTasks` | the task table and every offloaded node reference | caller's thread |
| `buffer_exchange/buffer_exchange.hpp` | `BufferExchange` | the transfers of every task in flight: the instances its inputs are read from, the progress of its outputs | pool worker opens a task, reader and monitor threads end it; its sources on a writer thread |
| `offload_coordination/held_nodes.hpp` | `HeldNodes` | the nodes a rule holds for an absent or busy target, and each waiting node's first offer | pool worker, reader thread, monitor thread |
| `offload_coordination/rule_placement.hpp` | `RulePlacement` | the decision for a node that has a winning rule; the master's own facts | pool worker |
| `offload_coordination/offload_marker.hpp` | `OffloadMarker` | which nodes of a compile may leave, and the one WARN about those that stay | compiling thread |
| `offload_coordination/offload_dispatcher.hpp` | `OffloadDispatcher` | the decision for each node the pool offers: a worker, a wait, a refusal or this machine | pool worker |
| `offload_coordination/node_sender.hpp`, `offload_coordination/task_sender.hpp` | `NodeSender`, `TaskSender` | a node as a task: its handles, its device, its raised versions; one task's entry in the pending table and its frame | pool worker |
| `offload_coordination/worker_part_runner.hpp` | `WorkerPartRunner` | the parts a plan cut onto a worker's device | the thread that launches the node |
| `offload_coordination/result_settler.hpp` | `ResultSettler` | the end of each task a worker answered | reader thread |
| `offload_coordination/local_completion.hpp` | `LocalCompletion` | the versions a node that ran here raises | pool worker |
| `offload_coordination/node_return.hpp` | `NodeReturn` | the way back to the scheduler: the one sequence for a taken task, for held nodes and for a slot nothing left through | monitor, reader and pool threads, the thread in `stop()` |
| `offload_coordination/transfer_frames.hpp`, `offload_coordination/buffer_sharing.hpp` | `TransferFrames`, `BufferSharing` | the frames that move buffer bytes; which buffers are shared, and the news that one is gone | reader thread; caller's thread |
| `cluster_monitor/cluster_monitor.hpp` | `ClusterMonitor` | the monitor thread; its own module | its own thread |
| `distributed_coordinator.hpp` | `DistributedCoordinator` | the bricks above, the clock they read, the table from message to brick, start and stop order | every thread of the seam |

### Worker

| Header | Class | Owns | Runs on |
| --- | --- | --- | --- |
| `dispatch_deduplication/dispatch_deduplicator.hpp` | `DispatchDeduplicator` | the task ids seen | reader thread |
| `master_link/master_link.hpp` | `MasterLink` | the registration, the heartbeat thread, the master watch, the final `LinkEnd` the agent reports as `WorkerEnd`; its own module | reader thread, the transport's service thread and its own thread |
| `master_link/master_connection.hpp` | `MasterConnection` | the open connection and its address, for the log and for the wait at the end | reader thread, the thread in `stop()` |
| `worker_identity.hpp` | `describe_worker()` | the `WorkerRegistration` an agent sends as `REGISTER` | the constructor's thread |
| `dispatch_executor/dispatch_executor.hpp` | `DispatchExecutor`, with `WorkerBufferCache`, `OperandPinner`, `DispatchJob`, `DispatchRecorder`, `DispatchSettler`, `HeldTasks` | the job queue, the exec thread, the pins and the device check of each job; its own module | reader thread enqueues, its own thread gathers |
| `process_environment/stop_signal.hpp` | `StopSignal` | the process's stop handlers and their flag | signal handler, main thread |
| `process_environment/environment.hpp` | `read_environment()` | the one read of an environment variable | caller's thread |
| `worker_session.hpp` | `serve_worker()`, `exit_code_of()` | one agent on a given transport, from start to exit code | caller's thread |

### Transport and codec

| Header | Class | Owns | Runs on |
| --- | --- | --- | --- |
| `frame_transport/outbox.hpp` | `Outbox` | one peer's control queue and stream list | any thread pushes, one writer pops |
| `frame_transport/connect_schedule.hpp`, `frame_transport/guarded_events.hpp` | `ConnectSchedule`, `GuardedEvents` | the wait between connection attempts; the guard that turns a throwing handler into one lost peer | connect thread; every thread that makes an event |
| `transport/transport_lifecycle.hpp` | `TransportLifecycle` | whether the transport may start, stop and take frames | any thread |
| `connection_opener.hpp` | `ConnectionOpener`, with `TCPAcceptor` and `TCPConnector` | the listening socket of a master; the one connection of a worker | the transport's service thread |
| `handshake_terms.hpp` | `check_handshake_terms()` | nothing | caller's thread |
| `unproved_links.hpp`, `unproved_link.hpp` | `UnprovedLinks`, `UnprovedLink` | the connections that have proved nothing yet; one socket and its side of the handshake, handed on as a `ProvedLink` with its keys | the transport's service thread |
| `peer_table.hpp` | `PeerTable` | the connections by `PeerID`, their ids and the bytes of those that left | any thread; the service thread joins |
| `peer_connection.hpp` | `PeerConnection` | one socket with its keys, its reader thread, writer thread and outbox | its two threads |
| `network_socket/socket.hpp`, `network_socket/listener.hpp`, `network_socket/socket_wait.hpp` | `Socket`, `Listener`, `wait_any_readable()` | the platform's socket calls | caller's thread |
| `wire/wire_codec.hpp`, `wire/wire_frame.hpp`, `wire/wire_messages.hpp`, `wire/handshake_messages.hpp` | field codec, `FrameHeader`, the seventeen messages | bytes only | caller's thread |
| `wire/frame_router.hpp` | `FrameRouter` | one handler per message, which gets it decoded, and one refusal for a payload that does not decode | reader thread |
| `wire/worker_registration.hpp` | `WorkerRegistration` | what a worker says of itself, the message `REGISTER` | caller's thread |
| `link_security/link_handshake.hpp`, `link_security/master_handshake.hpp`, `link_security/worker_handshake.hpp` | `LinkHandshake`, `MasterHandshake`, `WorkerHandshake` | one side's key pair, its secret and how far its handshake has come | the transport's service thread |
| `link_security/frame_encoder.hpp`, `link_security/frame_decoder.hpp` | `FrameEncoder`, `FrameDecoder` | one direction's key and the number of its next frame | writer thread; reader thread |
| `offload_coordination/offload_handles.hpp` | `OffloadHandles` | the handles baked on a fixed-buffer node | compiling thread writes, pool worker reads |

## distributed_coordinator.hpp

### Placement

A node no rule matches, or any node when no rule set is in force, is placed by the cluster's
`OffloadPolicy`, as before rules existed. A node with a winning rule is placed by `RulePlacement`
instead: on the worker its target names, on the device the target's device part picks from that
worker's facts, carried in `TASK_DISPATCH::device_index`; on the master when the target names the
master; and by the rule's `if_absent` when no alive worker matches. `prepare()` hands the
dispatcher the rules the compile resolved the nodes against, which `PlanCache::build` passes down,
and each node keeps them in `OffloadState::rules`; `Cluster::attach()` hands the coordinator a copy
of `Runtime::topology()`. A `Wait` for an absent target, and any rule whose target is alive but at
its `max_jobs`, hold the node in `HeldNodes`, without a thread; the node is offered again when a
worker registers, a task result, a resubmit or a dispatch that did not leave frees a slot, or a `Wait`
bound, counted from the first offer, passes. `Fail` ends the run through `OffloadSink::fail()` with an `InvalidState`
error that names the rule and the target. A rule's `deadline` replaces `task_deadline` for the
tasks it places. The details are in `offload_coordination/README.md`.

### Stop order

1. `PendingTasks::close()`, `HeldNodes::close()` and `WorkerDirectory::close()`: nothing more is
   dispatched or held. The
   directory marks every worker not alive, the way a lost peer is marked, and registers nobody
   from here on. A transport's `stop()` reports no loss, so this is what empties the counts.
2. `ClusterMonitor::stop()` joins the monitor.
3. `PeerDeparture::dismiss_all()` sends `GOODBYE` to every connected peer, registered or not, and
   waits until each has closed its connection, for at most 2 s or the liveness timeout, whichever is
   shorter. A peer that connects meanwhile is sent away too. The worker closes and the master waits,
   because a TCP connection the master shut down while a `HEARTBEAT` was on its way is reset, and a
   reset can cost the worker a `GOODBYE` it has not read yet.
4. `Transport::stop()` joins every reader, so no handler runs. A coordinator whose `start()` did
   not start the transport skips steps 3 and 4: the transport then belongs to another master.
5. `PendingTasks::drain()` and `NodeReturn::resubmit()`, then `HeldNodes::drain()` and
   `NodeReturn::offer()`: each node still out or held goes back to the scheduler, which the seam allows
   until `stop()` returns. `try_offload()` answers false from step 1, so they run locally.

`stop()` is `noexcept`. Nothing in the module rethrows or nests an exception: on this toolchain a
rethrow inside a helper and `std::throw_with_nested` crash at run time.

### Frame handlers

The coordinator's `Impl` is the transport's `TransportEvents` receiver. `on_frame()` asks
`WorkerAdmission::admits()`, refreshes the peer's liveness and hands the frame to a
`Wire::FrameRouter`, whose table `build_routes()` fills once, one row per message. A payload that does
not decode closes the peer through `PeerDeparture::drop_malformed()`.

| Frame | Goes to | Which |
| --- | --- | --- |
| `REGISTER` | `WorkerAdmission::admit()` | registers the worker, answers `WELCOME` with the session id, lets the worker take tasks, logs its name, endpoint and build and offers the held nodes again; a registered worker gets its `WELCOME` again and nothing else changes |
| `TASK_ACCEPTED` | `PendingTasks::acknowledge()` | ends the wait for the acknowledgement |
| `TASK_RESULT` | `ResultSettler::settle()` | takes the task, ends its transfers and completes, fails or returns the node, or its part through the `PartEnd`; a task that is not pending changes nothing |
| `BUFFER_REQUEST` | `TransferFrames::serve()` | sends the stream `BufferExchange::serve_pull()` makes for that worker |
| `BUFFER_CHUNK` | `TransferFrames::land()` | lands an output of a task that is out on that worker; any other chunk writes nothing and counts as a stale writeback |
| `BUFFER_ABORT` | `TransferFrames::abandon()` | drops what landed of the output, so the task's result returns its node |
| `PONG` | `WorkerDirectory::note_pong()` | with the round trip `ping_round_trip_micros()` measures |
| `HEARTBEAT` | `WorkerDirectory::note_heartbeat()`, `PendingTasks::note_heartbeat()` | keep the worker's figures and mark a task whose result was lost |
| `GOODBYE` | `PeerDeparture::leave()` | closes the peer and returns its tasks at once |

A registered worker that sends any other type is closed. `on_peer_refused()` hands a connection that
proved nothing to `RefusedConnections::record()`. The coordinator holds no `switch`, no mutex
and no counter; what it changes after construction is three lifecycle flags.

### A lost WELCOME

The master registers a peer on `REGISTER`. A worker whose `WELCOME` is lost is not registered on its own
side, answers no `PING` and sends `REGISTER` again every heartbeat interval. `admits()` passes it, so it
refreshes the peer's liveness, and `admit()` finds the peer registered: the session, the
worker id, the kernels and the slots stay as they are, and `WELCOME` goes out again.

### Losing a peer

`PeerDeparture` handles every way a peer leaves: `on_peer_lost()`, `GOODBYE`, a
malformed or unexpected frame. It forgets the peer's session and, for a registered
worker, takes its tasks and hands them to `NodeReturn::resubmit()`, the producers of the data the
worker alone held first. The directory forgets a peer once, so a second call for the same peer does
nothing. One line names the worker id, its name, its endpoint, the cause and the number of tasks
returned. A peer this side closes is closed before that: from then on a dispatch to it fails in
`send()` and is undone by `TaskSender`.

A peer that goes while the master stops is no loss: `peers_lost` stays, and its tasks go back with
all others in step 5 of the stop.

### Counters

Each brick counts what it causes, and `statistics()` reads their atomics only. `offloaded` adds the
dispatcher's count of whole tasks and the part runner's count of parts whose `TASK_DISPATCH` frame a
worker's queue took. `redispatched` is
the count of `NodeReturn`: every task and part it handed back, whoever took it. `stale_writebacks` is
the exchange's count of chunks that named another version than their task writes plus the chunks
`TransferFrames` refused. `cluster_statistics()` also asks the
transport for its byte counts, and `TCPTransport::statistics()` takes the peer table's mutex for
that.

`completed_remote` counts the tasks and parts whose result was `Succeeded` with every output whole.
`peers_closed_malformed` counts the peers closed for a malformed header, a frame whose seal fails or a
payload that does not decode. `handshake_rejected_auth` and `handshake_rejected_version` count
connections that never became a peer. The engine's seam has no statistics call, and a RunReport's offloaded count comes from
the scheduler.

`completed_remote`, `redispatched` and `peers_lost` rise before the node reaches the sink, so a caller
that reads the statistics when its run returns sees them.
`peers_closed_malformed` rises with the line that reports the peer, for a peer the directory still
knows; a peer it has forgotten was counted and logged when it was dropped.

## The monitor

`ClusterMonitor` lives in the `cluster_monitor` module (`modules/extension/cluster_monitor/README.md`):
the pass, the period and the wake time, the step that decides a pass and the shell that runs it. The
coordinator builds it with the clock every brick reads and calls `start()`, `stop()`, `wake_by()`, the
two setters, `liveness_timeout()`, `period()` and `statistics()`.

## worker_agent.hpp

### What the agent composes

`WorkerAgent` builds `WorkerBufferCache`, `DispatchDeduplicator`, `MasterConnection`, `MasterLink` and
`DispatchExecutor` over one transport and one `RuntimeContext`, and is the transport's only event
receiver. `describe_worker()` gathers what the link says of the worker, once, before the link is built. Its constructor takes a `Runtime` and reaches the context through
`Internal::ContextAccess`, as `Cluster::attach()` does. The agent holds the context's
`shared_ptr`, declared before the bricks, so the queue and the allocator they use are alive
until the last of them is destroyed, whatever happens to the `Runtime`. The agent also takes a
`Graph` and the `Interop` facade of that `Runtime` for the executor. A kernel runs on the queue of
the device its `TASK_DISPATCH` names (`device_index`), as a task of the runtime; the next section
says how. The executor refuses a dispatch whose device index the worker does not have with a
`TASK_RESULT` of `KernelFailed` and one WARN that names the task and the device; the kernel is not
called.

The cache gets its memory from the runtime's allocator, so each buffer is recorded, measured and
tracked for leaks like any other: device USM on the device of the dispatch for a queue kernel or a
part, pinned host USM for a host kernel. Its bytes move through a `USMHostAccess` on the same
allocator, so the reader thread that takes a chunk never touches memory a running kernel may hold.
`plan_cache_budget()` divides `cache_bytes` over the devices and the host; 0 takes half of each
device's memory. A device that reports no size gets 1 GiB and one WARN.
[A page of the design](../../../docs/design/LAYERED_EXECUTION/DISTRIBUTED_MEMORY.md) says why.

Every frame goes to `MasterLink::note_frame()` first and then through a `Wire::FrameRouter`, which
decodes the payload for the brick that owns the message:

| Message | Goes to |
| --- | --- |
| `WELCOME` | `MasterLink`, whose `LinkChange` the agent then acts on |
| `REJECT`, `GOODBYE`, `PING` | `MasterLink` |
| `TASK_DISPATCH` | `DispatchDeduplicator::mark_seen()`, then `DispatchExecutor::enqueue()` |
| `BUFFER_CHUNK` with purpose `PullReply` | `WorkerBufferCache::accept_chunk()` |
| `BUFFER_ABORT` | `WorkerBufferCache::abort_transfer()` |
| `BUFFER_RELEASE` | `WorkerBufferCache::release()` |

A payload that does not decode closes the connection with one WARN that names the master, the
type, the length and the offset of the field. A dispatch from a connection the link is not
registered on is ignored. On `RegisteredNewSession` the agent clears the cache and the seen ids; on
`Disconnected` it calls `DispatchExecutor::discard_queued()`, which drops the queued jobs and
aborts every open pull, so a task that waits for one fails as `InputUnavailable` at once
instead of after `pull_idle_timeout`. The executor sends `TASK_ACCEPTED` itself.

The agent logs `connected to master <address:port>` when a connection opens and the transport's
cause when the transport gives up. `MasterLink` logs registration and loss by peer number.

### How a batch runs

The exec thread runs dispatches in batches, and each batch is one run of the executor's `Graph`.
It takes the first queued job, has `OperandPinner` pin its buffers in the memory its kernel works in,
and records one task with `Recorder::task(access, body, On(device))`. The pinner asks the master for
every input the cache does not hold before it waits for the first, so the pulls of one job overlap. The
task's access names a borrowed buffer (`Interop::borrow()`) over each pinned view, its inputs as reads
and its outputs as writes. The thread then takes the next queued job the same way, until the queue is
empty. Jobs that arrive while a pull is open join the batch being built.

Two jobs end a batch early and open the next one: one that reads a buffer a whole task of the batch
writes, since the input is in no cache until the writer's run commits it, and one the cache has no
room for beside the batch, since the batch gives its memory back when it has run.

`Graph::run()` then runs the batch on the runtime's scheduler. Two tasks that name the same cached
allocation, a writer and a reader of one buffer or two writers of it, run in recording order; the
others run at the same time, on the runtime's worker threads and on the queues of their devices.
The body of a task waits for the events of the tasks before it, because a registered kernel takes
none, calls the kernel, waits for its event and copies each output into memory the task owns. It
returns a completed event, so each kernel in flight holds one worker thread. At most `min(batch
size, worker threads)` kernels are in flight; a batch holds at most `max_jobs` jobs, because the
queue does.

A task settles its job as its last step, on the pool thread that ran the kernel, so a result does not
wait for the longer jobs of its batch and the master fills the free place at once. A job that ran sends
the copies of its outputs as its output stream, and one that threw sends `KernelFailed`. After the run
the exec thread sends the same for each job the run never started. The cache
keeps an output as the buffer's next version only for a whole task that ran and whose master is still
connected; it drops the others. An output stream sends its copy, so a later task that writes the same
buffer cannot change what an earlier one sends, and the stream holds no cache pin. The batch gives
every pin back when its run has ended and every job is settled.

An output is pinned without a pull, so unless the job also reads the buffer its memory holds
uninitialised bytes or an older version, and the stream of a whole task sends the whole buffer back,
which the master writes over its own. A registered kernel therefore writes every byte of every output
it does not also read; a kernel that leaves some bytes as they were lists the buffer among its reads
too. Every borrowed buffer names one liveness token the executor holds for its whole life; the pins,
not the token, keep the memory alive across the run.

A batch ends at the first job it cannot take, so a job that arrives while a batch runs waits for
that run to end. The runtime runs one graph at a time, so a worker that shares its `Runtime` with
another graph sees its batch refused with `InvalidState` while that graph runs; its jobs then fail
as `KernelFailed`.

Two jobs of one batch that read one buffer version ask the cache one after the other: the first pulls
it, the second finds it. When a job fails while other pulls of it are open, they go on and serve the
job that asks next.

### Threads

| Thread | Runs |
| --- | --- |
| Transport reader | every `on_` call of the agent that names a peer, so the routing table and the handlers above |
| Exec (`DispatchExecutor`; `WorkerAgent::step()` when `own_threads` is false) | batch gathering, `OperandPinner` and its waits, `Graph::run()`, the results of jobs the run never started |
| Runtime worker pool | the task of each dispatch: its kernel, the copy of its outputs and its result |
| Transport service | `on_peer_refused()` and `on_connect_abandoned()` of the agent, which go to `MasterLink` |
| Heartbeat (`MasterLink`) | `HEARTBEAT`, a `REGISTER` that got no answer, the master watch, `Transport::stop()` for a link that ended |
| Transport writer | output streams |
| Caller | `start()`, `wait_for_end()`, `stop()`, `statistics()` |

### Stop order

1. The agent's phase becomes `Stopped`, and `on_peer_connected()` closes any connection that opens
   from here on.
2. `DispatchExecutor::stop()`: no more jobs, a `ShuttingDown` result per queued job, the running
   batch finishes, the exec thread is joined.
3. `MasterLink::say_goodbye()` queues `GOODBYE` and marks the link as leaving.
4. `close_peer()` on the registered connection, then a wait of at most 2 s for its
   `on_peer_lost()`. A transport's `stop()` drops queued control frames, and this is what gets the
   results and the `GOODBYE` onto the wire. The loss and a transport that then gives up are
   expected here; see the next section.
5. `Transport::stop()`: every reader and writer is joined and every kept stream is destroyed.
6. `MasterLink::stop()` joins the heartbeat thread; a `Running` end becomes `Stopped`.
7. One INFO line with the worker's counters. The cache is freed when the agent is destroyed.

A `start()` that fails stops the executor and the link and leaves no thread of the agent. It does
not stop the transport, which did not start for this agent and may be running for another. An
agent that ended
for a reason other than `stop()` still needs `stop()`.

### A loss the worker caused

`MasterLink` holds the rule, once: after `say_goodbye()` or `stop()` the link is leaving, and
`on_lost()` and `on_connect_abandoned()` then log at DEBUG, return `LinkChange::None` and change no
end, `on_connected()` closes the connection, and the heartbeat thread sends nothing. The link is
where it belongs because the link writes those lines and sends the `GOODBYE` that makes the next
loss the worker's own, so every composer of a link gets the rule, and the agent passes each loss
and each abandon to the link without a filter. The agent logs neither. A master that goes away while
`DispatchExecutor::stop()` still drains, before `say_goodbye()`, is a real loss and is logged as one,
unless that master had said `GOODBYE` itself.

### A link that ended

A link ends for good as `MasterUnreachable`, `RejectedAuthentication`, `ProtocolMismatch`,
`MasterLost` or `MasterLeft`. `MasterLink` then stops the transport from its heartbeat thread, once,
so the connector makes no further connection. The link holds the rule because `finish()` is the one place
an end becomes final, and because an event cannot call `Transport::stop()`, which joins the
thread the event runs on; the heartbeat thread is no transport thread. A stopped transport reports
no loss, so the link forgets its connection itself. The agent's `stop()` still runs the whole stop
order, and its `Transport::stop()` is then the second call, which does nothing.

### A PING before WELCOME

`on_ping()` answers only on the connection the link is registered on. A `PONG` sent before that
would keep a master waiting on a worker that takes no dispatch.

## worker_main.hpp

`run_worker(argc, argv, kernels)` parses the command line and calls
`run_worker(options, kernels)`, which is the whole worker process: it sets the log level, reads the
secret file, installs `StopSignal`, builds a `Runtime` and a TCP worker transport, and hands
them to `serve_worker()`. An application's `main()` registers its kernels and returns the call.

`serve_worker()` (`source/worker_session.hpp`) takes the runtime, any worker transport, the
registry, the agent's options and the stop signal. It builds the `WorkerAgent`, calls
`wait_for_end()` every 100 ms until the stop flag is set or the agent ends, stops the agent and
returns the exit code `exit_code_of()` maps the end to. A test drives it with an in-process
transport and `StopSignal::request()`.

### Flags

| Flag | Environment | Default |
| --- | --- | --- |
| `--master host:port` | `SR_MASTER` | required; port 0 is refused |
| `--secret-file path` | `SR_CLUSTER_SECRET_FILE` | none |
| `--name text` | `SR_WORKER_NAME` | the machine's host name, else `worker` |
| `--label key=value` | `SR_WORKER_LABELS` | none; the flag repeats, the variable lists pairs separated by `,` |
| `--max-jobs n` | `SR_WORKER_MAX_JOBS` | 1024; from 1 to 4294967295 |
| `--cache-bytes n` | `SR_WORKER_CACHE_BYTES` | 0, half of each device's memory |
| `--heartbeat-ms n` | `SR_WORKER_HEARTBEAT_MS` | 1000; at least 1 |
| `--pull-idle-timeout-ms n` | `SR_WORKER_PULL_IDLE_TIMEOUT_MS` | 5000; 0 waits without a limit |
| `--connect-timeout-s n` | `SR_WORKER_CONNECT_TIMEOUT_S` | 60; 0 waits without a limit |
| `--no-reconnect` | | reconnect on |
| `--log-level name` | | unchanged; `trace`, `debug`, `info`, `warn`, `error`, `fatal`, `off`; sets every category |
| `--version`, `--help` | | print and exit 0 |

A flag beats its variable, which beats the default. A variable set to nothing counts as unset.
Labels are the exception: the labels of `SR_WORKER_LABELS` come first and each `--label` follows, in
command-line order. A key must not be empty, a label must hold a `=`, a key may appear only once
across the variable and the flags, and a key or a value holds at most 255 bytes; the first label that
breaks a rule makes the command line invalid. `run_worker()` hands the labels to its `Runtime`
through `RuntimeConfig::labels`, and `WorkerAgent` sends the facts of `Runtime::topology()` (system,
devices, labels) in `REGISTER` beside its own name. The master keeps these facts with the connection
they came on and hands them to the offload policy in `WorkerLoad::facts`, and to `RulePlacement`,
which matches a placement rule's target against them (`offload_coordination/README.md`); a worker
that reconnects sends them again. A value follows its flag as the next argument or after `=`. `parse_worker_options()` holds this
table once; the usage text of `--help` is generated from it. The parser takes the environment
through an `EnvironmentReader`; the overload without one reads the process's own environment, and
is the one a worker program calls.

The default name is what `host_name()` of `topology/host_identity.hpp` returns, the name the OS gives
the machine; a machine that reports none is named `worker`.

### Exit codes

| Code | When |
| --- | --- |
| 0 | the stop flag was set and the agent stopped in order, or the master said `GOODBYE` as it stopped and `--no-reconnect` was given; also `--help` and `--version` |
| 1 | a bad or unknown flag or value, a missing master, an unknown log level, a secret file that cannot be read or holds fewer than 32 bytes or more than 1 MiB; one line on the error stream, prefixed `sushiruntime worker: `, says which. Also an option the transport refuses, such as no secret for a master that is on no loopback address, or a label the wire cannot carry; one ERROR record says which |
| 2 | the transport gave up before the first registration (`WorkerEnd::MasterUnreachable`) |
| 3 | the master proved another secret: at the first attempt of a worker that never had a session, else after 60 s of such refusals |
| 4 | the other end speaks another protocol version or is no master, after the same time as code 3 |
| 5 | the master was lost after a registration, without a `GOODBYE`, and `--no-reconnect` was given |
| 70 | an exception reached `run_worker()`, the runtime could not be made, the agent did not start for a reason no option names, or the registry is null |
| 130 | a second signal; the handler ends the process without running destructors |

### Signals

`StopSignal` installs one handler for SIGINT, SIGTERM and, where the C runtime defines it,
SIGBREAK, through `std::signal`. The handler sets one lock-free flag and arms itself again; a
signal that finds the flag set calls `std::_Exit(130)`. `request()` sets the same flag from a test.
The flag is one per process, which is why at most one `StopSignal` exists at a time.

## Protocol versions

| Version | Release | What changed |
| --- | --- | --- |
| 1 | v0.3.0 and earlier | Frame `[u32 length][u8 type]` in native byte order, payloads written as raw structs, nine message types. No authentication, and a buffer travelled whole in one frame. Removed with `protocol.hpp` |
| 2 | v0.4.0 | 12-byte little-endian header: magic `SRDP`, version, type, flags, payload length of at most 1 MiB. Sixteen messages with fixed-width fields. A four-message handshake with HMAC-SHA256 proofs in both directions. Buffers travel in chunks, and a task's output chunks precede its result. `TASK_ACCEPTED`, `BUFFER_ABORT`, `BUFFER_RELEASE`, `REJECT` and `GOODBYE` are new |
| 3 | v0.4.0 | The frame and the sixteen messages of version 2. A task's dispatch carries its own operation, name and parameters |
| 4 | v0.5.0 | `HELLO` carries the worker's operating system, devices and labels; `TASK_DISPATCH` carries the index of the device that runs the kernel |
| 5 | v0.6.0 | Every field that names a buffer holds its 16-byte `GlobalHandle` in place of a 64-bit id |
| 6 | v0.8.0 | `TASK_DISPATCH` carries the range of a part and the bytes it writes of each output; each device of `HELLO` carries its key and its profile |
| 7 | v0.10.0 | `HELLO`, `CHALLENGE` and `PROOF` hold two public keys and the proofs alone, and `REGISTER`, the seventeenth message, carries what a worker says of itself. With a secret every frame behind `PROOF` is encrypted and carries a 16-byte tag |

`Wire::K_PROTOCOL_VERSION` in `wire/wire_frame.hpp` holds the current number. Master and worker
must carry the same version: the reader checks it on every frame and there is no negotiation. The
header and the first three fields of REJECT and GOODBYE are frozen for every later version, so two
versions can always refuse each other in words. The tests in `tests/extension/wire/` hold the golden bytes of
every message and fail on a layout change, which is when the number and this table move.
