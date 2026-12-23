# frame_transport

The module holds what both transports share: the queue that orders the frames a link sends, the wait
between a worker's connection attempts, the guard around the events, the spacing of the lines of a
failure that repeats, and the helpers that encode a message and queue it as one control frame. It is
an internal module: its headers reach the modules that name it and the tests, and are never installed.
It is built with the distributed layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is
in `SushiRuntime::Distributed`.

It depends on `core`, `log`, `transport` and `wire`.

## Public entry points

| Header | Holds |
| --- | --- |
| `outbox.hpp` | `Outbox`, `PopStatus` |
| `frame_sending.hpp` | `send_message()` |
| `control_frame.hpp` | `send_control()`, `send_status_words()` |
| `connect_schedule.hpp` | `ConnectSchedule`, `ConnectScheduleOptions` |
| `guarded_events.hpp` | `GuardedEvents` |
| `logged_attempt.hpp` | `is_logged_attempt()` |
| `frame_transport_log_category.hpp` | `K_FRAME_TRANSPORT_LOG_CATEGORY` |

## outbox.hpp

`Outbox` holds what is queued for one peer: control frames first, in the order they were pushed and at
most as many as its capacity, then the buffer streams, one frame of each in turn.

## connect_schedule.hpp

`ConnectSchedule` says how long a worker's endpoint waits before its next attempt. The endpoint makes the
attempts, reads its own clock and reports each result with the time. The wait starts at
`backoff_initial`, doubles after each attempt up to `backoff_ceiling`, and starts over after a connection
that lasted as long as the ceiling.

| Report | Means | Ends the attempts |
| --- | --- | --- |
| `on_connected()` | the connection proved the secret | never |
| `on_failed()` | no master, or none that answered in time | once `connect_timeout` has passed and no attempt ever connected; the last wait ends just after it, so the endpoint gives up on time |
| `on_refused()` | the other end answered as no master with this secret would | at once when no attempt ever connected, else once every attempt of `refusal_limit` (60 s) was refused |
| `on_lost()` | the connection ended | at the first loss with `reconnect` off |

A failure or a connection between two refusals starts the refusal limit over.

## guarded_events.hpp

`GuardedEvents` makes the calls of a `TransportEvents` and catches what they throw, so a handler's error
costs one peer and not the process. Each throw writes one ERROR in the `frame_transport` category. A throw
from the connection or the frame event returns the `PeerLoss` (`HandlerFailed`, with the exception's
words) the transport then ends that peer with. A throw from the events that name no open connection, the
loss, the refusal and the abandoned connect, is logged and ends nothing.

## logged_attempt.hpp

`is_logged_attempt()` answers true for the first failure of a loop and for every tenth, so a master that
stays away costs a worker's log one line in ten attempts. The transports and `MasterLink` ask it.

## frame_sending.hpp

`send_message(transport, peer, message)` encodes a wire message and queues it with
`Transport::send()`. It returns `TooLong` for a message that does not encode, and what the transport
said for every other. `DispatchExecutor` sends its answers through it, because it acts on a refusal.

## control_frame.hpp

`send_control(transport, peer, message)` sends a frame whose sender goes on whether or not it left:
`PING`, `PONG`, `HEARTBEAT`, `GOODBYE`, `BUFFER_RELEASE`, `REGISTER` and `WELCOME`. A frame that
was not queued writes one DEBUG in the `frame_transport` category, `<frame> to peer <n> was not
queued: <reason>`, with the reason from `send_status_words()`. The master's coordination bricks, the
monitor and `MasterLink` send through it.
