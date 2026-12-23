# master_link

The module holds the worker's side of the master connection: the registration, the heartbeat, the
watch on the master's silence, the end a refused worker comes to, and the pure step that decides what
the link's thread does. It is an
internal module: its headers reach the modules that name it and the tests, and are never installed.
It is built with the distributed layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is
in `SushiRuntime::Distributed`.

It depends on `core`, `log`, `transport` and `wire`, and its source on `frame_transport`.

## Public entry points

| Header | Holds |
| --- | --- |
| `link_tick.hpp` | `plan_link_tick()`, `LinkTickInput`, `LinkTick`, `LinkPhase`, `LinkAction` |
| `master_link.hpp` | `MasterLink`, `MasterLinkOptions`, `LinkChange`, `LinkEnd` |
| `master_connection.hpp` | `MasterConnection` |
| `master_link_log_category.hpp` | `K_MASTER_LINK_LOG_CATEGORY` |

## link_tick.hpp

`plan_link_tick()` decides what the thread does at a time, from the state of the link: a link that
ended stops its transport once; a registered link closes a master silent for the liveness timeout
(and waits for the loss), else sends a `HEARTBEAT` when one is due; a link that waits for its `WELCOME`
sends `REGISTER` again after one heartbeat interval without it. It also gives the time of the
next look. It reads no clock and touches no thread.

## master_link.hpp

### The link

`MasterLink` registers with the master on each connection and watches that it stays there. The
`on_*` members are the transport's events, called from the reader thread, and each returns a
`LinkChange` the agent acts on. The link owns one mutex and releases it before it calls the
transport or a probe. It reads the `Clock` port it is given for every interval, so a test moves a
`ManualClock` and calls `step()`, which does what is due on the calling thread and returns when the
next thing is due. `start()` runs the same step on the link's own thread. `LinkEnd` mirrors the agent's
`WorkerEnd`, which the agent maps one to one.

### The registration

The transport reports a connection once both ends have proved the secret. The link then sends
`REGISTER`, the `Wire::WorkerRegistration` it is built over, and sends it again after each heartbeat
interval without a `WELCOME`. The first `WELCOME` registers the link and later ones on the same
connection change nothing. A `REJECT` ends nothing by itself: the link keeps its words and names them in
the line of the loss that follows, since a master that is full now may have room at the next attempt.

### How a refused worker ends

`on_refused()` records a connection whose other end proved nothing and logs it at WARN, the first and
every tenth in a row. The transport alone decides whether another attempt is worth it. When it gives up,
`on_connect_abandoned()` turns the last refusal into the end and writes one ERROR with the cause and what
to do about it:

| Last refusal | End |
| --- | --- |
| `WrongProof` | `RejectedAuthentication` |
| `VersionMismatch`, `NotAHandshake` | `ProtocolMismatch` |
| any other, or none since the last connection | `MasterLost` when the link had registered, else `MasterUnreachable` |

### Leaving

After `say_goodbye()` or `stop()` the link is leaving: a loss or an abandoned connect is logged at
DEBUG and changes no end, and a new connection is closed.

## master_connection.hpp

`MasterConnection` remembers which connection to the master is open and its address, for a log line of
a caller that holds only the peer id. `wait_until_closed()` blocks until that connection has ended or a
timeout passed; the agent closes the connection and waits there until its last frames, `GOODBYE` among
them, have left.
