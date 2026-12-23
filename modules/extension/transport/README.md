# transport

The module holds the vocabulary every link of a cluster speaks: the endpoint a peer listens on, the
type of each message, the cluster-wide handle of a buffer, and `Transport`, the interface a master
or a worker passes frames through. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`. Its headers
are installed: a program that names an endpoint or writes its own transport includes them.

It depends on `core`. The in-memory adapter of `Transport`, `InProcessTransport`, is the module
`in_process_transport`.

## Public entry points

| Header | Holds |
| --- | --- |
| `endpoint.hpp` | `Endpoint`, `EndpointParseResult`, `EndpointParseStatus` |
| `message_type.hpp` | `MessageType`, `message_type_name()` |
| `buffer_handle.hpp` | `BufferHandle` |
| `transport.hpp` | `Transport`, `TransportEvents`, `FrameSource`, `PeerID`, `PeerRefusal`, `PeerLoss`, `SendStatus`, `TransportResult` |
| `transport_lifecycle.hpp` | `TransportLifecycle` |
| `recording_transport_events.hpp` | `RecordingTransportEvents`, `RecordedFrame`, `RecordedLoss` |

## transport.hpp

### The transport contract

A transport moves frames of protocol version 7. It proves the secret on each new connection, checks
each frame's 12-byte header and its seal, and knows nothing about what a payload means. What a
worker says of itself crosses above it, in `REGISTER`, so both transports exercise the same session
code.

**Security.** The interface names no secret: an adapter that needs one takes it with its own options,
as `TCPTransport` does, and the units above the transport neither hold nor pass it. A connection is a
peer once both ends have proved the secret, so nobody above the transport meets a connection that has
proved nothing. An adapter other machines can reach refuses an empty secret with `SecretMissing`. With
an empty secret on a loopback address the same handshake runs and the frames after it stay unsealed.
The in-process fabric has both ends in one process, so it proves and seals nothing.

**Peers.** A transport numbers its peers from 1 and never reuses a number. A worker that
reconnects is a new `PeerID` on the master, and each connection to the master is a new `PeerID` on
the worker. There is no fixed id for the master and no peer count on the interface.

**Start and stop.** `start(events)` is called once. A master binds and listens inside it, so a port
that is taken comes back as `BindFailed` with the endpoint and the OS reason in the message.
On `Ok` a master's message is the endpoint it listens on. A worker returns `Ok` with an empty
message and connects on its own thread. A second `start()` returns `AlreadyStarted`.
`stop()` is `noexcept`, blocks until every transport thread has ended and makes no event once it
returns; it closes peers without `on_peer_lost()`. A stopped transport does not start again.

**Events.** For one peer: `on_peer_connected()`, then `on_frame()` in the order the peer sent, then
`on_peer_lost()` exactly once, never two at a time. Events of different peers may overlap. The
payload span is valid during `on_frame()` only. An event may call `send()`, `send_stream()` and
`close_peer()`, also for its own peer; it must not call `start()` or `stop()`. An exception that
leaves `on_frame()` is caught by the transport, which closes that peer with `HandlerFailed` and
keeps the process alive. The transport does not log a loss; the receiver does, because only the
receiver knows whether the peer was a registered worker.

**Refusals.** `on_peer_refused()` reports a connection that ended before its other end was a peer, with
a `PeerRefusal`: the cause, the address, the other end's version after `VersionMismatch`, and the
reason in words. It has no `PeerID` and may overlap the events of a peer. The receiver logs it, and
spaces its lines, since anyone who reaches a port can cause refusals.

**Sending.** `send()` copies a control frame into the peer's queue and returns; it never waits for
a socket. `send_stream()` hands over a `FrameSource`, which the peer's writer asks for one frame at
a time. The writer sends every queued control frame, then one stream frame, taking the peer's
streams in turn, so a control frame waits behind at most one chunk. Control frames to one peer keep
their order, and so do the frames of one stream; a control frame queued after a stream may arrive
before the stream's frames. A result that must follow its output bytes is therefore the last frame
of the same stream. `QueueFull` means the control queue is at its bound and nothing was queued.

**Closing.** `close_peer()` returns at once. Sends to the peer return `UnknownPeer` from that
point, streams are dropped, queued control frames are written for a bounded time, and
`on_peer_lost()` reports `ClosedLocally`.

Over TCP the writer gets `close_linger` (1 s) to write those frames. A writer that has already
waited that long inside one socket write when `close_peer()` is called has had its time:
`PeerConnection::close()` shuts the socket itself, the reader reports the loss at once and the
queued frames are dropped. A write that has waited for less runs on until it ends or
`write_idle_timeout` passes, and in the second case the loss is reported as `WriteStalled`. The
in-process transport has no such wait: its pump never blocks in a send, `Outbox::close()` drops
the streams, and the next round of the pump reports the loss.

**A worker that cannot connect.** `on_connect_abandoned()` is called once when a worker-side
transport stops trying: the time allowed for the first connection ran out, the master was lost
and reconnecting is off, or the other end answered as no master with this secret would. A wrong
answer is the end at once for a worker that has never had a master in this run, and after 60 s of
wrong answers alone for one that has
([why](../../../docs/design/LAYERED_EXECUTION/LINK_SECURITY.md#refusals-nobody-signed)).

### Writing an adapter

An adapter holds a `TransportLifecycle` and gives it what its own start and stop do, so the part of the
contract about starting once and stopping once is written in one place. `start(opening)` runs the
opening on the first call only and returns what it returned; an opening that fails gives back what it
took. `stop(closing)` runs the closing only for a transport that runs. `is_running()` holds from before
the opening until before the closing, and takes no lock, so every `send()` may ask it.

The name given to the constructor begins the refusals: "the TCP transport was started before; a
transport starts once".

### Recording the events

`RecordingTransportEvents` is the in-memory adapter of `TransportEvents`. It keeps the connections that
opened, the frames with a copy of each payload, the losses, the refusals and the abandoned connects, in
the order the transport reported them, and it answers nothing. `wait_for_connections()`,
`wait_for_frames()`, `wait_for_losses()`, `wait_for_refusals()` and `wait_for_abandoned()` return when
their count is reached or after the time given, so a test that runs a transport needs no sleep. Control frames to one peer keep their order, so a frame sent after the ones
under test and seen to arrive shows that they arrived too.
