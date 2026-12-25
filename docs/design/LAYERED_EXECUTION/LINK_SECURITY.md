# Security of the link

A page of [layered execution](README.md). It says how a master and a worker prove the cluster's
secret to one another, how every frame after that is protected, and what a connection that has
proved nothing may cost the master. It is the content of phases 31 and 32. The code is described in
the READMEs of [`distributed`](../../../modules/extension/distributed/README.md) and
[`link_security`](../../../modules/extension/link_security/README.md).

## The problem

Frames carry the tasks a worker runs and the bytes a master writes into its buffers, and a port is
open to everyone who can reach it. Five faults follow for a link that only checks a secret when a
peer joins:

- Someone on the path reads every frame, changes an input on its way to a worker or an output on
  its way back, or sends a task of their own.
- A connection that says nothing holds a place and two threads until its limit. With 64 places and
  5 s, 64 silent connections every 5 s keep all workers out.
- A stranger's payload reaches a codec whose lists vary in length, before anything is proved.
- One forged refusal ends a worker for good, since its process exits on it.
- A worker that was given no secret serves whoever answers at its master's address.

## What it protects against

| Someone who | Can | Cannot |
| --- | --- | --- |
| reaches the port | cost the master a socket for each connection, and one key agreement for each `HELLO` | keep workers out with silent connections, hold a thread, or have more than 88 bytes interpreted |
| listens on the path | see which machines talk, and the type, length and time of every frame | read a buffer, a task or the name of a node, now or once they hold the secret file |
| changes packets on the path | end a connection, and keep it from coming back while they stay there | change, drop, repeat or reorder a frame unnoticed, or end a worker with one frame |
| holds the secret | act as any worker, or as the master | |

## The handshake runs in the link

The TCP transport runs the handshake, and a connection becomes a peer once it has proved the
secret. `on_peer_connected()` therefore means "authenticated", and nothing above the transport
knows a nonce, a proof or a key.

| Step | Frame | Payload | Sealed |
| --- | --- | --- | --- |
| 1 | `HELLO`, worker to master | worker's public key, 32 bytes | no |
| 2 | `CHALLENGE`, master to worker | master's public key and proof, 64 bytes | no |
| 3 | `PROOF`, worker to master | worker proof, 32 bytes | no |
| 4 | `REGISTER`, worker to master | build id, node name, operating system, devices with their profiles, labels, operations, `max_jobs`, cache budget | yes |
| 5 | `WELCOME`, master to worker | worker id, session id, timings, `chunk_bytes` | yes |

The worker checks the master's proof before it sends its own. A worker with another secret
therefore finds out at step 2, and a wrong `PROOF` needs no answer: the master counts it and
closes. `REGISTER` leaves right behind `PROOF`, so joining takes two round trips. The monitor closes
a peer that has not registered within `ClusterOptions::registration_timeout`.

Steps 1 to 3 have fixed lengths, and a frame of another type, length or version ends the connection
before its payload is read.

The in-process fabric runs steps 4 and 5 only. Both of its ends are in one process, which nobody
else can reach.

## Keys

```
shared       = X25519(own private key, the other end's public key)
salt         = worker_public || master_public
prk          = HKDF-Extract(HKDF-Extract(salt, secret), shared)
master_proof = HKDF-Expand(prk, "SRDP7 master proof", 32)
worker_proof = HKDF-Expand(prk, "SRDP7 worker proof", 32)
master_key   = HKDF-Expand(prk, "SRDP7 master frames", 32)
worker_key   = HKDF-Expand(prk, "SRDP7 worker frames", 32)
```

Each end draws an X25519 key pair for one connection and forgets it when the handshake ends. Both
find the same shared value, and nobody who only sees the two public keys can. The secret proves who
the ends are; the shared value keeps the traffic closed to someone who reads the secret file later,
because the private halves are gone by then.

Two HKDF-SHA256 extractions join the secret, the public keys and the shared value, and the expansion
gives four values. Knowing one of them helps nobody to find another. Both key pairs are fresh, so no
two connections share a key and a frame recorded on one is refused on every other. Each direction has
its own key, so a frame sent back to its sender is refused as well. Besides the proofs, steps 1 to 3
carry the public keys and the version. The public keys are the salt and the version is in the labels:
a change to either on the way makes the proofs fail. A public key that gives zero with every private
key ends the handshake, since whoever sent it would know the shared value.

A worker draws its pair before `HELLO`. The master draws one when a whole `HELLO` has arrived, so a
connection that says nothing costs it no arithmetic.

## A sealed frame

| Bytes | Hold |
| --- | --- |
| 0 to 11 | The header, readable. Its length counts the payload without the tag |
| the next n | The payload, encrypted |
| the last 16 | The tag over the header and the encrypted payload |

The cipher is ChaCha20-Poly1305. Its nonce is the number of frames sent before this one in the same
direction: 32 zero bits, then the number in 64 bits, little-endian. The number is never sent,
because TCP keeps the order and both ends count to the same value. The first frame that arrives
changed, out of its turn or a second time fails its tag. The reader then ends the connection with
`PeerLossCause::BadSeal`, before a byte of the frame reaches a handler. From there it is a lost
worker like any other: its tasks go out again, and it reconnects.

The writer encrypts the payload in the buffer it already owns, and the reader decrypts in the one
it reads into. Sealing adds 16 bytes to a frame, one pass over the payload at each end, and no
copy.

With an empty secret, steps 1 to 3 run under the empty secret and the frames after them stay
unsealed. `start()` refuses it on an address other machines can reach, for a worker as for a
master.

## Connections that have proved nothing

The master's accept thread runs every handshake. It waits on the listener and on all unproved
connections at once, so a connection costs a socket and a few hundred bytes, and no thread.
`TCPMasterOptions::max_unproved_peers` caps them at 32. They are counted apart from `max_peers`,
which holds only connections that have proved the secret. A connection leaves the set when it
proves the secret, when it breaks a rule of the handshake, or at `TCPMasterOptions::handshake_timeout`.
That limit runs from the accept and no byte moves it, so a peer that sends one byte a second gains
nothing.

A connection that arrives at a full set takes the place of another: the oldest one of the address
that holds the most places, the newcomer counted. The oldest address goes first when two hold as
many. A host that opens connections without end pushes out its own. A worker that is pushed out all
the same comes back after its backoff.

Whoever reaches the port can cause refusals, so the master writes at most one log line in 10 s for
each cause of a refusal. The line says how many it stands for.

The two threads of a peer start once it has proved the secret. If `max_peers` are open by then, the
master answers with a sealed `REJECT(busy)` and the worker tries again later.

## Refusals nobody signed

A wrong proof of the master, a header of another version, bytes that are no frame: anyone on the
path can make each of them. They still have to end a worker whose secret file or build is wrong,
because the person who has just started it waits for the exit code. A worker that has met no master
with its secret in this run therefore ends at the first one.

A worker that has met one knows that its secret and its version are right. It logs the refusal,
goes on connecting, and ends only when every attempt of the last 60 s was refused. A supervisor can
then start it again, on the new build if the cluster was upgraded meanwhile. `GOODBYE` is sealed,
so only the master can send a worker away.

## A master that stops

A master that stops sends each worker a `GOODBYE` and leaves the connection open; the worker closes
it. The reader closes because a TCP connection the master shut down while a `HEARTBEAT` was on its way
is reset, and a reset can cost the worker a `GOODBYE` it has not read yet. The master waits for the
workers for at most 2 s or the liveness timeout, whichever is shorter, since a worker silent for the
liveness timeout counts as dead anyway. A worker that reads `GOODBYE` and leaves the closing to the
master costs it that time and nothing else, so the protocol version stays 7.

## Where the parts live

| Module | Part |
| --- | --- |
| `link_security` | X25519, HKDF-SHA256, ChaCha20-Poly1305 and the four values of a connection; the state machine of each side, `MasterHandshake` and `WorkerHandshake`, which takes bytes and holds no socket and no clock; the form of a sealed frame, `FrameEncoder` and `FrameDecoder`; the choice of the place a full set gives up |
| `network_socket` | The wait on a listener and many sockets at once |
| `wire` | The five messages of protocol version 7. The header and the first three fields of `REJECT` and `GOODBYE` are frozen, so a peer of another version is refused in words |
| `transport` | `on_peer_refused()` reports a connection that never became a peer. The interface names no secret |
| `distributed` | `TCPTransport`, whose options hold the secret and the handshake limit; the set of unproved connections, each a socket with its state machine and its limit; the keys in `PeerConnection` |
| `offload_coordination`, `master_link` | `REGISTER` carries a whole `Wire::WorkerRegistration`, which `MasterLink` sends on each connection and `WorkerAdmission` registers and answers with `WELCOME` |

The secret is `TCPMasterOptions::secret` on the master and `--secret-file` on the worker, whose program
puts it into `TCPWorkerOptions::secret`. Phase 32 makes the keys that phase 31 uses. Both change the
wire, so one release carries them under one version number.

## Tests

- The vectors published in RFC 7748, RFC 8439 and RFC 5869 are the oracles of X25519, of the cipher
  and of HKDF. An independent implementation in Python gives the expected values of a whole derivation.
- The two state machines run against each other in memory with equal secrets, different secrets, a
  proof sent back to its maker and another version.
- A relay between the two ends of a TCP link changes, drops and repeats one frame. Each time the
  connection ends and the worker registers again.
- Silent connections fill the set and a worker still joins. A connection that sends one byte at a
  time is closed at the limit.

## Decisions

The owner delegated the choice of methods in this layer to the engineer and may overturn any row.

| Id | Decision | Set aside |
| --- | --- | --- |
| L1 | The handshake runs in the link, before a connection is a peer | Keys handed down by the session layer after its own handshake: the facts in `HELLO` stay readable, an unproved peer still reaches the codec, and the switch to sealed frames falls in the middle of a queue |
| L2 | A separate HKDF output for each proof and each key | The secret itself as the MAC key of every connection |
| L3 | ChaCha20-Poly1305, written in `link_security` beside SHA-256 | A TLS library, which is an external dependency; AES-GCM, whose usual table lookups leak the key through cache timing on a CPU without AES instructions; a MAC alone, which leaves the data readable |
| L4 | The protocol version names the cipher | Negotiating it: a list that someone on the path can try to shorten, for a choice nobody needs yet |
| L5 | The number of a frame is counted and never sent | A field in the header: 8 more bytes, and a second value to check |
| L6 | The header stays readable | Encrypting it under a second key, which hides a type and a length that size and timing give away |
| L7 | Unproved connections share the accept thread | Two threads for each, which a silent connection holds until its limit |
| L8 | A full set gives up the oldest connection of the address that holds the most | Refusing the newcomer, which keeps a worker out for as long as the set is full; giving up the oldest of all, which one fast host can use against everybody |
| L9 | An unsigned refusal ends a worker at once only until it has met a master with its secret | Always, which lets one forged frame end a worker; never, which hides a wrong secret file from whoever starts the worker |
| L10 | `start()` refuses an empty secret on an address others can reach | A check in each caller, which the next caller forgets |
| L11 | The state machines and the form of a frame are in `link_security`, which names `transport` and `wire` | In `distributed`, where the logic would share a unit with sockets and threads, and a test of it would need both |
| L12 | An X25519 exchange in `HELLO` and `CHALLENGE`, in the bytes the nonces would take, joined with the secret by HKDF | Nonces and the secret alone, which let whoever reads the secret file later open every connection recorded before; an exchange without the secret, which proves nobody |
| L13 | The transport that needs a secret takes it with its own options | A parameter of `Transport::start()`, which every transport would have to take and the in-process one would ignore; a field of `ClusterOptions`, which hands the key to a layer that never uses it |

L3 holds while the layer takes no external dependency, and that is the owner's to decide. A TLS 1.3
library with a pre-shared key would replace the state machines and the sealer. Nothing above the
transport would change.

## Sources

- RFC 5869, section 3.1: nonces that two parties exchange may serve as the salt. Section 3.2: a
  label keeps the outputs of one derivation apart.
- RFC 7748, section 6.1: the X25519 exchange, and the check for a shared value of zero.
- RFC 8439, section 4: a counter is an acceptable nonce, the tag is compared in constant time and
  never shortened.
- WireGuard's protocol page: the same nonce layout, 32 zero bits and a 64-bit little-endian
  counter, with one key for each direction.
- RFC 4987, section 3.4: giving up the oldest half-open connection works while a handshake is
  faster than a flood fills the queue, and is no defence against a faster one. L8 adds the address
  for that reason. OpenSSH counts unauthenticated connections by address too
  (`PerSourceMaxStartups`).

## Limits

- One secret serves the whole cluster, so a worker that is taken over can pose as the master.
- The code of the cipher, the hashes and the key exchange is the project's own and has had no review
  from outside.
- A flood can still keep a worker out when about 32 connections arrive within the worker's round
  trip, each from an address of its own or all from the worker's.
- Published vectors show that the primitives compute the right values. That they take the same time
  for every key rests on code with no branch and no index that depends on a secret, and no test shows
  it.
- One core seals or opens 962 MiB/s (944 to 968), in frames of 256 KiB and of 1 MiB alike, and a
  handshake costs each side 0.7 ms (`Benchmark_LinkSecurity`, release build, 15 samples, Ryzen 5
  7600X, 2026-12-23). Over loopback on that machine 256 MiB reaches a worker and comes back in 870
  and 927 ms sealed, in 217 to 251 ms unsealed (`cluster_transfer`, medians of two and three runs).
  Sealed, that is 550 to 590 MiB/s: above a 2.5 Gbit/s network, about half of a 10 Gbit/s one, where
  sealing is what limits a transfer.
