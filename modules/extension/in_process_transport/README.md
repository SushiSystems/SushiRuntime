# in_process_transport

The in-memory adapter of the `Transport` port: a master endpoint and any number of worker endpoints
that pass version 7 frames inside one process, through a fault policy a test sets. It is built with
the distributed layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is in
`SushiRuntime::Distributed`. Its headers are installed.

It depends on `core`, `log` and `transport` through its headers, and on `wire` and `frame_transport`
in its source. Nothing in `distributed` includes it; the tests of `distributed` and of this module
use it as the fake of a link.

## Public entry points

| Header | Holds |
| --- | --- |
| `in_process_transport.hpp` | `InProcessTransport`, `InProcessMasterOptions`, `InProcessWorkerOptions` |
| `in_process_fabric.hpp` | `InProcessFabric`, `FaultPolicy`, `FaultedFrame`, `FaultAction`, `FrameDirection` |
| `transport_drive.hpp` | `TransportDrive` |
| `thread_drive.hpp` | `ThreadDrive` |
| `executor_drive.hpp` | `ExecutorDrive` |
| `in_process_transport_log_category.hpp` | `K_IN_PROCESS_TRANSPORT_LOG_CATEGORY` |

## in_process_fabric.hpp

One `InProcessFabric` joins one master endpoint and any number of worker endpoints, made with
`InProcessTransport::make_master(fabric)` and `make_worker(fabric)`. The fabric numbers worker
endpoints from 0 in the order they are made; that index, not a `PeerID`, is what
`set_partitioned()` and a `FaultPolicy` name, because it stays the same across reconnects.

A `FaultPolicy` sees every frame as it enters the fabric, control or stream, as a `FaultedFrame`:
direction, worker index, type, flags and payload. A partition discards frames in both directions
and tells neither side, which is a half-open link; the connection ends only when the master's
liveness check closes the peer. A policy may hold a frame until `flush_held()`, which delivers the held
frames in their order or, given a seed, in the order the seed fixes. The fabric holds at most 100 000
frames; the first one above that logs one WARN and is dropped, as each later one is until a flush.

## in_process_transport.hpp

Both ends of a fabric are in one process, which nobody else can reach. Its options therefore hold no
secret, a connection opens without a handshake and its frames are not sealed. A worker joins with
`REGISTER` and `WELCOME`, as it does over TCP.

`control_queue_frames` in `InProcessMasterOptions` and `InProcessWorkerOptions` bounds the control
frames queued per peer; a `send()` past the bound returns `QueueFull`. A bound of 0 refuses every
control frame, which is how a test makes the link refuse a send.

### The drive

Every endpoint takes one `TransportDrive`, never null: `make_master()` and `make_worker()` take it as
their last argument, a `ThreadDrive` when it is left out. Each time the endpoint has work (a frame in
its inbox, a queued send, a new connection) it asks the drive for one pump round, never two waiting
at once, and the round delivers the inbox, moves outbound frames and, on a worker, makes a due
connection attempt. The drive's `now()` times the worker's reconnect delay and connect timeout, and
the endpoint never reads another clock. `ConnectSchedule` of `frame_transport` decides both waits, as it
does for the TCP worker; the time to the first connection counts from the endpoint's first round.

- `ThreadDrive` runs the rounds on a thread that `start()` makes and `stop()` joins, and wakes itself
  for a connection attempt through `post_round_at()`; it reads the steady clock.
- `ExecutorDrive` posts each round as a job of an `Executor` and reads the clock it was given. Over a
  `SeededExecutor` events are made on the thread that steps it, so a test of the distributed layer
  runs small and replays its interleaving from the seed; a test advances its `ManualClock` and calls
  `InProcessFabric::wake_all()` to run an attempt that came due.

Both pass `TransportDriveContract`.
