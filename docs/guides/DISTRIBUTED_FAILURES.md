# Distributed failures

What the master and the workers do when a worker is lost, goes silent, stalls, loses a task, or
disagrees with the master on the secret or the protocol version, and how each case shows in
the statistics. [The distributed guide](DISTRIBUTED_GUIDE.md) says how to start the layer.

A run that completes leaves the same bytes in the master's buffers as a run with no cluster. The
master takes a task back whenever it cannot be sure of the result. It ends the task's transfers, so
late bytes of the old attempt are refused, raises the version of the task's outputs and resubmits
the task. A buffer the task both reads and writes keeps its old bytes until every new one has
arrived, so the second attempt starts from what the first one started from. One failure leaves no
bytes to start from, and there the run ends with an error: the last section describes it.

## A worker is lost

The worker's process dies or its connection breaks. The master logs:

```
worker 1 "node-b" 192.168.1.11:50312 lost: closed by the peer; 1 tasks returned to the scheduler
```

The cause is `closed by the peer`, `closed by this side`, `read or write failed`, `write stalled`,
`malformed frame`, `a frame was changed, lost or repeated on its way` or `a frame handler failed`,
followed by the reason in brackets when there is one. A worker that stops in order gives `said GOODBYE`
and its reason. One that breaks the protocol gives `sent` and the frame at fault. The returned tasks go
to another worker or run on the master. `peers_lost` rises by one and `redispatched` by the number of
tasks.

## A frame arrives changed

With a secret every frame carries a seal that names its place in the connection. The first frame that
was changed, left out, repeated or put out of its turn does not open. The side that reads it ends the
connection with `a frame was changed, lost or repeated on its way`, and no byte of the frame reaches a
buffer or a task. On the master it is a lost worker like any other, and `peers_closed_malformed` rises
too. The worker connects and registers again.

TCP itself drops nothing and repeats nothing. When this line comes back, look for a device or a program
on the path that rewrites the traffic, or for bad memory in one of the machines.

## A worker goes silent

A worker that sends no frame for `liveness_timeout` is closed. Every frame counts, including the
chunks of a long transfer, so a slow link is not a silent one. The master logs two lines:

```
worker 1 sent no frame for more than 5000 ms; its connection is closed and its tasks return to the scheduler
worker 1 "node-b" 192.168.1.11:50312 lost: closed by this side; 1 tasks returned to the scheduler
```

The worker, if it is still alive, sees the close, reconnects and registers again.

## A link stalls

A link stalls when the other machine stops taking bytes: the connection stays open and nothing
moves. Two timers watch for it. The liveness timeout closes a worker that has also stopped
sending, with the two lines above. `write_idle_timeout` (5 s) closes a peer whose socket takes
no byte for that long, even while frames still arrive from it; the cause in the log is then
`write stalled (no byte left for 5000 ms)`.

## One task goes missing

The worker is alive and one task never comes back. The master takes it back and logs at most one
such line per worker per second:

```
task 42 taken back from worker 1: no result within the task deadline; it is resubmitted to the scheduler
```

The cause is one of `no result within the task deadline`,
`the worker did not acknowledge the dispatch` or `the worker's heartbeats stopped listing it`.
The last two apply even with `task_deadline` at 0.

## The master is lost

The master is the one process a run cannot lose: the run ends with it. A worker goes on. It logs the
loss, drops the tasks it had queued and reconnects:

```
master (peer 1) lost: closed by the peer; queued jobs are dropped and the transport decides whether to reconnect
cannot reach master 192.168.1.10:5555 (192.168.1.10): <OS reason>; attempt 1, next in 200 ms
```

The `cannot reach master` line is logged for the first failed attempt and every tenth after it.
A master that goes silent without closing the connection is noticed after the liveness timeout:

```
no frame from master (peer 1) for 5012 ms (limit 5000 ms); closing the connection so the transport can reconnect
```

With `--no-reconnect` the worker exits with code 5 instead.

## The master stops

A master that stops in order, through `detach()` or the runtime's destruction, says so to each worker.
The worker closes the connection and logs this at INFO, with no warning:

```
master (peer 1) said GOODBYE (detach): the master stops; this worker closes the connection
```

It then tries to reach the master again as after a loss, so it serves the next run that listens on the
same address. With `--no-reconnect` it exits with code 0.

The master waits for the workers to close, for at most 2 s or the liveness timeout, whichever is
shorter. A worker that hangs costs that time and one line, which counts the peers:

```
1 peers did not close their connection within 2000 ms of this master's GOODBYE; the master closes them
```

The master then takes back every task that is still out and runs it locally. It logs
`distributed master stopped; 3 tasks returned to the scheduler`.

## The secrets differ

The worker checks the master's proof first, finds it wrong and closes the connection without
sending a proof of its own. It logs two lines and exits with code 3:

```
no session with the master at 192.168.1.10:5555: it holds another secret; failure 1
the handshake with master 192.168.1.10:5555 failed, attempt 1; give both machines the same secret file; this worker serves no one from here on
```

The master never sees a wrong proof, so it counts nothing and cannot name the reason. All it
logs is:

```
refused a connection from 192.168.1.11:50312: the connection ended during the handshake (the peer closed the connection); 0 more of this cause since its last line
```

When you see that line on the master, read the worker's log. On the master, `handshake_rejected_auth`
and the cause `it holds another secret` appear only for a peer that does send a wrong proof, which a
worker built from this code does not.

The master writes at most one such line in 10 s for each cause, however many connections it refuses.
The number at its end says how many it left out.

## The versions differ

Master and worker must speak the same protocol version; there is no negotiation. The master
logs this, counts `handshake_rejected_version`, tells the other side and closes:

```
refused a connection from 192.168.1.11:50312: it speaks another protocol version (the peer speaks protocol v6 and this build v7; build both ends from one commit); 0 more of this cause since its last line
```

The worker logs two lines and exits with code 4:

```
no session with the master at 192.168.1.10:5555: it speaks another protocol version: the peer speaks protocol v7 and this build v6; build both ends from one commit; failure 1
the handshake with master 192.168.1.10:5555 failed, attempt 1; build both from one commit and check the master's address; this worker serves no one from here on
```

A program that is no part of the cluster, such as a port scanner or a browser, is refused with
`it sent no handshake (HELLO of 32 bytes was due; the first four bytes 0x47455420 open no frame)`. One
that connects and says nothing is closed after `TCPMasterOptions::handshake_timeout` with
`it did not prove the secret in time`.

## A worker is refused after it had a session

The two cases above end a worker at once only while it has never completed a handshake. Its secret
file or its build is then wrong, and the person who has just started it is waiting for the exit code.

A worker that has completed one knows that its own secret and version were right. The master may
have been restarted with a new key, or an upgrade may have reached it first. The worker logs the
refusal, the first and every tenth, and goes on connecting. When it has met nothing but refusals for
60 s it exits with code 3 or 4, and a supervisor can start it again with the new file or the new build.

## The kernel fails on the worker

The worker logs the failure and keeps serving:

```
task 42: the kernel of operation <id> did not finish: <reason>; reported as kernel failed
```

The master resubmits the task and `redispatched` rises. The same happens when an output does not
fit the worker's cache (`cannot allocate ... bytes for buffer ...`), when an input does not
arrive within the pull idle timeout (`input buffer ... did not arrive`), and when the worker has
no kernel for the operation.

## A device of the master refuses a copy

The master copies a worker's bytes into device and shared memory with its own device. When that
copy fails, because the device was lost or has no resources left, the task runs again.

There is one exception. A task that reads and writes one buffer has its output collected on the host
and written into the buffer at its end. If the device refuses a copy in the middle of that write, the
buffer holds old bytes in some places and new ones in others, and no attempt could start from it.
`run()` returns `ErrorCode::DeviceLost`:

```
the result of node "gemm" from worker 1 went only partly into a buffer the node also reads, because a device refused a copy; that buffer holds old and new bytes, so write it again before the next run
```

A part of a split node that updates one of its operands ends the run in the same way.
