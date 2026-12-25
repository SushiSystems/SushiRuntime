# Distributed execution guide

How to run one task of a graph on another machine: start a master, start a worker, write the
kernel the worker runs, share the buffers it touches, and read what happened afterwards. What
the code does underneath is in
[`modules/extension/distributed/README.md`](../../modules/extension/distributed/README.md).

## 1. What the layer is for

A master is a normal runtime with a cluster attached. A worker is a second process, usually on a
second machine, that has registered kernels by name. When a task of the master's graph names one
of those kernels and every buffer it touches is shared, the master can send the task to the
worker: the worker pulls the input bytes, runs its own copy of the kernel and streams the output
bytes back into the master's buffers. Your program reads the result where it always did.

Compiled code does not cross the network. A task carries an `OperationID`, the hash of the
operation's name, its parameters and its buffer handles (an id, a version and a size). The worker
must therefore have been built with a kernel registered under the same name.

A node that states a split can also run in parts across the devices when work sharing is on. A
part placed on a worker's device is sent the same way: the task carries the part's range and the
byte runs it writes, and the worker writes only those runs back into the master's buffers. Only a
node whose every buffer was shared with `Cluster::share` is cut onto workers; share them before the
graph's first run. A graph is planned again before its next run when a worker joins or leaves.

Every task keeps a local fallback: the kernel given to the verb that recorded it. A task the
master does not send, or takes back, runs on the master, so a cluster that is down costs time
and the result stays correct.

The layer is off by default. Build it with `sr build --distributed`, which sets the CMake option
`SR_ENABLE_DISTRIBUTED`; without it nothing under `modules/extension/distributed/` is compiled.
The layer adds no third-party dependency: the TCP transport uses the platform's sockets, and the key
exchange, the hashes and the cipher of §2 are written in the `link_security` module.
`sr test --distributed` runs its tests.

## 2. Trust model

The layer trusts the machines of the cluster and does not trust the network between them.

With a shared secret, the master and a worker prove to each other at the handshake that they
hold the same key. Each side also draws a key pair for this connection and sends its public half
(X25519). HKDF-SHA256 makes two proofs and two keys from the secret and the value both pairs share. The
worker checks the master's proof before it sends its own. The secret never travels.

Every frame after the handshake is sealed with ChaCha20-Poly1305 under the key of its direction. The
payload is encrypted, and a tag covers the header and the payload:

| Someone who | Can | Cannot |
| --- | --- | --- |
| reaches the port without the secret | open connections, each of which the master closes after `handshake_timeout` at the latest | register as a worker, receive a task, read or write a buffer, or take a place from a registered worker (§12) |
| listens on the wire | see which machines talk, and the type, the length and the time of every frame | read a buffer, a task or the name of a worker, also when they recorded the traffic and get hold of the secret file later; learn the secret |
| sits on the path and can change packets | end a connection, keep it from coming back while they stay there, and end a worker with forged refusals: at the first when it has never completed a handshake, after 60 s of them when it has | change, drop, repeat or reorder a frame unnoticed, since the first such frame ends the connection; pass the handshake as either side, or replay a recorded one |
| holds the secret | register as a worker, pose as the master, request the bytes of any shared buffer, return any bytes as a task's output | |

A worker is trusted to run the kernel it registered. The layer defends against a worker that
crashes, stalls or answers late. It does not check the values a worker returns.

The key exchange, the cipher and the hashes compute the vectors published in RFC 7748, RFC 8439,
RFC 5869 and FIPS 180-4. Nobody outside the project has reviewed them.

Without a secret the same handshake runs under an empty key, which authenticates nobody, and the
frames travel as they are. The TCP transport starts that way only on a loopback address, on a master
and on a worker alike; the default bind of `127.0.0.1` is one.
[Security of the link](../design/LAYERED_EXECUTION/LINK_SECURITY.md) has the form of a sealed frame and
the reasons.

## 3. Run the demo

`applications/examples/distributed_demo.cpp` is a master and
`applications/examples/distributed_worker.cpp` is its worker. `sr build --distributed` builds
both. On one machine no secret is needed, because the master listens on loopback. Start the two
in either order, each in its own terminal:

```
sr run sr_distributed_demo --distributed
sr run sr_distributed_worker --distributed -- --master 127.0.0.1:5555
```

[The examples README](../../applications/examples/README.md) has the demo's flags, its output
and the two commands for two machines.

## 4. Start a master

```cpp
        auto runtime = Runtime::create().value();

        auto secret = read_secret(options.secret_file);
        if (!secret)
        {
            std::fprintf(stderr, "distributed_demo: %s\n", secret.error().message.c_str());
            return 1;
        }

        const bool is_authenticated = !secret->empty();
        Distributed::TCPMasterOptions listener;
        listener.bind = options.listen;
        listener.secret = std::move(*secret);
        auto transport = Distributed::TCPTransport::make_master(std::move(listener));
        auto attached = Distributed::Cluster::attach(runtime, transport);
        if (!attached)
        {
            std::fprintf(stderr, "distributed_demo: %s\n", attached.error().message.c_str());
            return 1;
        }
        Distributed::Cluster& cluster = *attached;
```

Source: `applications/examples/distributed_demo.cpp`

The demo includes `<SushiRuntime/distributed/distributed.hpp>` beside the umbrella header.
`options.listen` is the `Endpoint` the demo built from `--bind` and `--port`, and `read_secret`
calls `SharedSecret::from_file` when a file was named.

`Cluster::attach` builds the master, binds the port, starts it and installs it on the runtime.
It returns a `Result<Cluster>`. When it listens, the transport logs a line that names the address and
says whether authentication is on, and the master one that starts `distributed master listening on` and
names the protocol version.

The handle it returns is a view: copies name the same master, and destroying one changes
nothing. The runtime stops the master when the runtime is destroyed; `cluster.detach()` does it
sooner. Either tells the workers and waits up to 2 s for one that does not answer. `attach` returns
`InvalidState` while a run is in flight and `Unsupported` for a runtime that `Runtime::create_host()`
made, which sends no node to a worker.

Wait for your workers before the first run, with `cluster.wait_for_workers(count, timeout)`. A
graph decides at compile time which of its tasks
may leave, and it marks a task only when a registered worker has the kernel at that moment.

### Where it listens

`TCPMasterOptions::bind` defaults to `127.0.0.1` and port 0, which takes any free port;
`transport->local_endpoint()` returns the port after `attach` has returned. To accept workers from
other machines, write the address out: `0.0.0.0`, `::` or the address of one interface.

| `TCPMasterOptions` field | Default | Meaning |
| --- | --- | --- |
| `bind` | `127.0.0.1`, port 0 | Address and port to listen on |
| `secret` | empty | The key workers must prove they hold |
| `handshake_timeout` | 5000 ms | Time a new connection has to prove the secret |
| `backlog` | 16 | Pending connections the OS may queue |
| `max_peers` | 64 | Workers that have proved the secret (§12) |
| `max_unproved_peers` | 32 | Connections that have proved nothing yet (§12) |
| `control_queue_frames` | 4096 | Control frames queued per peer before a send is refused |
| `write_idle_timeout` | 5000 ms | Closes a peer whose socket takes no byte for this long |

The secret cannot be copied, so the options are moved into `make_master`.

### When a secret is required

A transport other machines can reach does not start with an empty secret, and `attach` returns the
refusal. For TCP that is every bind address other than `127.0.0.0/8`, `::1` and `localhost`. §13 quotes
the message.
A worker without a secret refuses the same way to join a master at any other address, and exits with
code 1.

### Make a secret file

The secret is a file of at least 32 bytes and at most 1 MiB, read byte for byte, so both
machines must hold the same file. Make 32 random bytes once and copy the file to every machine
over a channel you trust:

```
head -c 32 /dev/urandom > cluster.key
chmod 600 cluster.key
```

[The examples README](../../applications/examples/README.md) has the PowerShell form.

`SharedSecret::from_file(path)` returns a `Result`: the secret, or `InvalidAccess` when the file
cannot be read or its length is outside those bounds, with a message that names the file. `SharedSecret::from_environment(name)` reads the
file a variable names and returns the empty secret when the variable is unset. No call takes the
secret itself as text, because a process list would show it.

### Cluster options

| `ClusterOptions` field | Default | Meaning |
| --- | --- | --- |
| `policy` | null, which selects `LeastLoadedOffloadPolicy` | Chooses the worker of each task (§8) |
| `kernels` | null | A registry the master keeps alive; the master reads no kernel from it |
| `liveness_timeout` | 5000 ms | Silence after which a worker is closed; workers are told in `WELCOME` |
| `task_deadline` | 30000 ms | Longest time a task is out without a result, counted from its dispatch or from the last chunk its worker sent or took; 0 sets no bound |
| `registration_timeout` | 5000 ms | Time a connection that proved the secret has to register |
| `chunk_bytes` | 262144 | Data bytes per buffer chunk, from 4096 to 1048512 |

`cluster.liveness_timeout(...)` and `cluster.task_deadline(...)` change the two timings on a
running master; `liveness_timeout` returns `InvalidState` for a value below 1 ms. A worker that is already registered keeps the liveness value its `WELCOME`
carried.

`attach` returns `InvalidState` when a run is in flight, `liveness_timeout` or
`registration_timeout` is below 1 ms, `chunk_bytes` is out of range or the transport does not start,
as when its port is taken or its secret is missing. A null transport stops the process. `attach`
starts the new master before it touches one that is already attached, so a failed `attach`
leaves that one installed and working.

## 5. Start a worker

A worker is your own program, because the kernels are compiled into it. Its `main` registers
them and hands over to `run_worker`:

```cpp
#include <SushiRuntime/distributed/distributed.hpp>

#include "distributed_kernels.hpp"

using namespace SushiRuntime;

int main(int argc, char** argv)
{
    auto kernels = make_sushi<Distributed::KernelRegistry>();
    DistributedDemo::register_kernels(*kernels);

    // run_worker() reads the flags, serves the master until a signal and returns the exit code.
    return Distributed::run_worker(argc, argv, kernels);
}
```

Source: `applications/examples/distributed_worker.cpp`

`register_kernels` is the function of §6.

`run_worker` reads the flags, loads the secret, builds a runtime, connects, serves the master
until a signal and returns the exit code.

### Flags, exit codes and signals

`--master host:port` is the one required flag; `--secret-file path` names the key file. `--help`
prints every flag, and each flag that takes a value but `--log-level` has an environment variable. The tables of
flags, defaults and exit codes are in [the module README](../../modules/extension/distributed/README.md),
section "worker_main.hpp". The codes a deployment meets: 1 when a flag, a value or the secret is
wrong or missing, 2 when the master was not reached within the connect timeout (60 s by default), 3
when the secrets of the two machines differ, 4 when the other end speaks another protocol version or is
no master, 5 when the master was lost and `--no-reconnect` was given. With that flag a master that
stops in order ends the worker with 0.

`run_worker(argc, argv, kernels)` refuses a flag it does not know. If your worker has flags of
its own, parse the command line yourself, fill a `WorkerOptions` and call
`run_worker(options, kernels)`. That overload reads no environment variable.

The first SIGINT or SIGTERM (and SIGBREAK on Windows) asks the worker to stop. It takes no more
tasks, reports the queued ones as shutting down, lets the running kernel finish, sends `GOODBYE`
and exits 0. The master takes the worker's tasks back at once. A second signal ends the process
with code 130 and runs no destructor.

### Reconnection

The worker tries the master again after every failure, waiting 100 ms and doubling up to 5 s. It
resolves the host name on every attempt. `--connect-timeout-s` bounds only the wait for the first
completed handshake; from then on the worker reconnects for as long as it runs, unless
`--no-reconnect` was given. A master that answers with another secret or another protocol version
ends it all the same: at the first answer before that handshake, after 60 s of nothing else once
the worker has completed one.

A worker that reconnects is a new worker to the master, with a new id. When it finds a master
process other than the one it knew, its `registered` line ends in `new session` and it empties
its buffer cache, because buffer ids start again in every master process.

### A worker inside your own process

`WorkerAgent` is the same worker without `main`, which the tests use to run a master and a
worker in one process; the module README describes it under "worker_agent.hpp".

## 6. Write a kernel

A kernel is a function the worker calls with the task's buffers. It submits work on the queue it
is given and returns the event:

```cpp
    /** @brief Names the operation that adds two float vectors element by element. */
    inline constexpr auto K_VECTOR_ADD = "demo.vector_add"_op;
```

Source: `applications/examples/distributed_kernels.hpp`

```cpp
    inline sycl::event add_vectors(
        sycl::queue& queue, SushiRuntime::span<const SushiRuntime::Distributed::BufferView> inputs,
        SushiRuntime::span<const SushiRuntime::Distributed::BufferView> outputs,
        const SushiRuntime::NodeOptions&)
    {
        const float* a = inputs[0].as<const float>();
        const float* b = inputs[1].as<const float>();
        float* sum = outputs[0].as<float>();
        const std::size_t count = outputs[0].size_bytes / sizeof(float);
        return queue.parallel_for(sycl::range<1>(count), [a, b, sum](sycl::id<1> id)
        {
            add_element(a, b, sum, id[0]);
        });
    }

    /** @brief Registers the kernel of every operation of the demo. */
    inline void register_kernels(SushiRuntime::Distributed::KernelRegistry& kernels)
    {
        kernels.register_kernel(K_VECTOR_ADD, add_vectors);
    }
```

Source: `applications/examples/distributed_kernels.hpp`

Both blocks are in the namespace `DistributedDemo`. `add_element()` of the same header writes
one element of the sum.

A `BufferView` is an address and a size in bytes. The views arrive in the order the task lists
its buffers and stay valid until the returned event completes. `as<T>()` casts the address and
checks nothing, so take element counts from `size_bytes`. The last argument is the node's
`NodeOptions`: its name, its operation and its `parameters`, at most eight 64-bit values.

Touch the views only in the work you submit. On a worker they are device memory, which the function
itself cannot read or write by address on a GPU. A kernel that computes on the CPU, or hands the
bytes to a library that takes host pointers, is registered with
`KernelRegistry::register_host_kernel(id, kernel)`: it takes the views and the options, no queue, and
works on them in the call. A worker gives it pinned host memory. On the master the local fallback
works on your own buffers, so allocate the ones such a kernel touches with `Residency::Host`; a host
access to `Residency::Shared` memory ends the process on Windows with CUDA while any kernel runs.

Write every byte of every output, unless the task also reads that buffer. The memory of an output
that is only written holds whatever was there before, and the worker sends all of it back.

Register a kernel with `KernelRegistry::register_kernel(id, kernel)` before you hand the
registry to `run_worker`, which seals it; registering on a sealed registry breaks a
precondition. The id is a hash of the name,
computed at compile time, so the master and the worker agree when they spell the name the same.
A name no worker registered leaves the task on the master, and the master says so (§7).
Workers of one cluster may register different kernels: the master offers a task only to a
worker that registered its operation.
Put the ids and the kernels in one header that both programs include, as
`applications/examples/distributed_kernels.hpp` does.

A kernel may throw. The worker catches the exception, reports the task as failed and keeps
running, and the master resubmits the task. A worker runs the tasks of a batch at the same time,
each on the device its dispatch names, except tasks where one writes a buffer the other reads or
writes, which run in recording order. Each result leaves when its kernel ends. A task that arrives
while a batch runs starts with the next batch, so give a worker of long host kernels a `max_jobs` of
about twice its threads and cut the work into tasks of a second or two.

### Adding the task on the master

The node states the operation in its `NodeOptions`, and the kernel given to the verb is the local
fallback:

```cpp
        auto a = cluster.share(runtime.buffer<float>(count).value());
        auto b = cluster.share(runtime.buffer<float>(count).value());
        auto sum = cluster.share(runtime.buffer<float>(count).value());

        const float* a_data = a.data();
        const float* b_data = b.data();
        float* sum_data = sum.data();
```

Source: `applications/examples/distributed_demo.cpp`

```cpp
        // The node names its operation; a worker runs the kernel registered for the same id.
        NodeOptions vector_add;
        vector_add.operation = DistributedDemo::K_VECTOR_ADD;

        auto graph = runtime.graph();
        graph.add(count, Reads(a, b), Writes(sum),
                  [a_data, b_data, sum_data](std::size_t index)
                  {
                      DistributedDemo::add_element(a_data, b_data, sum_data, index);
                  },
                  vector_add);
        graph.run().value();
```

Source: `applications/examples/distributed_demo.cpp`

The lambda runs when the task stays on the master, so it must compute what the kernel computes.
The demo keeps the two equal by calling `add_element()` from both.

`record_registered_task()` (`registered_task.hpp`) removes the second statement of the work: it
takes a `KernelRegistry` and records a task that runs the registered kernel on this machine, or
on a worker once a cluster is attached. Here a kernel of `register_host_kernel()` runs on the
runtime's worker threads, so the tasks that stay use every core. It records through a `Recorder&`,
so a graph calls it inside `extend()`;
`tests/extension/distributed/test_distributed/test_offload.cpp` shows the call.

## 7. Share buffers

A buffer can cross only after you share it. `Cluster::share(buffer)` shares one buffer and
`Cluster::share(state)` shares both allocations of a stepped field; `share(handle, bytes)`
shares the bytes of a handle you own. `share` is a member of the handle `attach` returned, so a buffer cannot be
shared before a cluster exists. The buffer may be `Residency::Shared`, `Residency::Device` or
`Residency::Host`; the master copies the first two on the device that owns them. A
`Residency::Planned` buffer stops the process, because the runtime may move its memory while a
worker's bytes are copied. The first block of §6 shares three buffers.

A task may leave only when all of these hold at compile time: it names an operation, a
registered worker has a kernel for that operation, every buffer it reads or writes is shared,
it does not list one buffer twice among its writes, and it writes each of them whole. When a graph has
tasks that name an operation and fail one of the other four, the master logs one line per compile:

```
2 of 3 op-tagged nodes will run locally: 1 no live worker for the op, 1 buffer not shared, 0 buffer written twice, 0 buffer written in part (first: op <id>)
```

A worker sends every output back whole, so a task that writes `buffer.region(...)` stays on the
master, where its neighbour may be writing the rest. To spread such work over workers, record one node
over the whole buffer and give it a split (`NodeOptions::split`): each part then sends only the bytes
it writes. A late-bound task (`dynamic_kernel()`) stays as well in every step that sets it a window
smaller than its width, because a worker is told the parameters of a task and not its window.

The master owns every shared buffer and gives each a version. A worker caches the bytes it
pulled and asks again only when the version has moved. The master raises the version whenever a
task writes the buffer, locally or on a worker. If you write a shared buffer through a path the
runtime does not see, do it between two runs, since a task that is out may be reading it, and call
`cluster.bump_buffer(buffer.handle())` so workers pull the new bytes. When a shared buffer is released,
the master tells the workers to drop it.

A task that reads and writes one buffer leaves the old bytes in it until its output is back whole. A
task that is taken back therefore runs again on what it read the first time. While such a task is out,
the master holds what comes back in host memory, up to the size of the buffer.

A worker keeps a buffer in the memory of each device that uses it, and in host memory for a host
kernel. Its cache holds at most `--cache-bytes` in all; without the flag each device gives half of its
memory. When there is no room it evicts the least recently used buffer that no running task holds.

## 8. What the default policy does

With a placement rule set in force, the rules decide first; [the placement guide](PLACEMENT_GUIDE.md)
says how. What follows is what happens to a node no rule matches.

At dispatch the master asks an `OffloadPolicy` which worker gets the task, or none. The default,
`LeastLoadedOffloadPolicy`, keeps a task whose inputs total under 64 KiB on the master and
otherwise picks the worker with the lowest estimated cost. Section "offload_policy.hpp" of the
[`cluster_load` README](../../modules/extension/cluster_load/README.md) has the estimate and which
workers are offered.

To send every task whatever its size, pass a policy with a threshold of 0:

```cpp
        options.policy = std::make_shared<LeastLoadedOffloadPolicy>(0);
```

Source: `tests/extension/distributed/test_distributed/vector_add.hpp`

To write your own, implement `OffloadPolicy::pick_worker` and return the `worker_id` of one of
the workers you were offered, or nothing to run the task locally. The call runs on a pool thread
while the master's worker directory is locked, so every other dispatch's choice of a worker waits
for it; call nothing of the `Cluster` from it.

A task is offered to workers at most twice in one run. After the second attempt comes back, it
runs on the master.

## 9. Read the statistics

`cluster.statistics()` returns a `ClusterStatistics`. Counters count since `attach`; the fields
are read one by one, not at one instant.

| Field | Counts |
| --- | --- |
| `offloaded` | Tasks, and parts of a cut node, queued to a worker. One sent twice counts twice |
| `declined` | Dispatches of an offloadable task that ran on the master instead. The policy picked no worker, a placement rule kept the task here, no worker had room, the task had used its two attempts, its step had set it a window, a buffer had been released, or the send was refused |
| `completed_remote` | Tasks and parts a worker finished with every output byte back on the master |
| `redispatched` | Tasks taken back from a worker and resubmitted: the worker was lost, it reported a failure, the task was reaped, or the master stopped |
| `stale_writebacks` | Output chunks the master refused, because their task was not out on a worker or they named another version than it writes |
| `handshake_rejected_auth`, `handshake_rejected_version` | Connections refused for a proof made with another secret; connections refused for another protocol version. A worker with another secret leaves before it sends a proof and moves neither |
| `peers_lost` | Registered workers that left for any reason but the master's own stop |
| `peers_closed_malformed` | Peers closed for a header that is wrong, a frame whose seal does not open or a payload that does not decode |
| `tasks_reaped_deadline` | Tasks with no result within `task_deadline`, or within the deadline of the placement rule that placed them |
| `tasks_reaped_unacknowledged` | Dispatches no worker confirmed within the liveness timeout |
| `tasks_reaped_lost_result` | Tasks a worker confirmed and then stopped listing in two heartbeats in a row |
| `bytes_sent`, `bytes_received` | Bytes the transport wrote and read, headers included |
| `chunks_sent` | Buffer chunks served to workers that pulled an input |
| `chunks_received` | Output chunks the master accepted |
| `transfers_aborted` | Pulls the master ended early, because no task of that worker reads the buffer any more, the buffer was released, or the device refused the copy |
| `send_queue_full` | Dispatches refused because the worker's control queue was full |
| `alive_workers` | Workers registered and answering now |
| `pending_tasks` | Tasks out on a worker now |
| `held_nodes` | Nodes a placement rule holds now, waiting for their worker to come back or to free a slot |
| `workers` | One `WorkerSnapshot` per alive worker |

A `WorkerSnapshot` holds the worker's `id`, `name` and `endpoint`, the `facts` of its `REGISTER`
(name, operating system, labels and devices), its `inflight` count, the
`rtt_micros` of its last ping, the `free_mem` of its last pong, the `queue_depth` and
`cache_bytes` of its last heartbeat, and `ms_since_last_frame`.

When every offloaded task comes back, `completed_remote` follows `offloaded` and the reap
counters stay at 0. `declined` counts the offloadable dispatches the master ran itself, such as
tasks under the policy's 64 KiB threshold.
`tasks_reaped_unacknowledged` above 0 means a worker did not answer a dispatch, most often because its
job queue was full (`--max-jobs`). `tasks_reaped_lost_result` above 0 means a worker ran a task and
could not send its result; its log says why.

`cluster.offloaded()`, `declined()`, `redispatched()`, `stale_writebacks()` and
`alive_workers()` return single values without building the worker list.

A worker logs its own counters once, when it stops, in a line that starts `worker stopped:`.

### Measure a link

`sr bench cluster_transfer` times one task between a master and one worker: what a task costs beside
its bytes, and the time and rate of 4, 64 and 256 MiB both ways and one way. Run it between two of
your machines before you decide how large a task has to be to leave the master.
[Its README](../../applications/benchmarks/cluster_transfer/README.md) has the command for each machine.

## 10. What happens when something fails

[Distributed failures](DISTRIBUTED_FAILURES.md) walks through each case: a lost, silent or
stalled worker, a frame that arrives changed, a missing task, a lost master, a secret or a version that
differs, and a kernel that fails on the worker.

## 11. Protocol versions

The wire protocol is version 7, and a peer of another version is refused. Build the master and
every worker from one commit; `--version` on a worker prints the version it speaks.
[The module README](../../modules/extension/distributed/README.md) has the frame layout.

## 12. Limits

| Limit | What it means for you |
| --- | --- |
| One secret for all | Every machine holds the same secret, so a worker that is taken over can pose as the master (§2) |
| Workers at once | `max_peers` (64) of them. One more is refused with `REJECT(busy)` and tries again after its backoff |
| Strangers at the port | A connection that has proved nothing costs the master a socket and no thread, and `max_unproved_peers` (32) may be open. One above that takes the place of the oldest connection of the address that holds the most. A flood can still keep workers out: 32 connections within a worker's round trip, from as many addresses or all from the worker's own. Keep the port behind a firewall |
| Frame size | A frame's payload is at most 1 MiB. A buffer of any size crosses, because it travels in chunks; a task's dispatch, with its list of buffer handles, must fit in one frame |
| Chunk size | `chunk_bytes` is 256 KiB by default and must lie between 4096 and 1048512 (1 MiB less 64). The master chooses it and tells each worker in `WELCOME` |
| Short tasks | A task costs its way to the worker and back beside its kernel. With no bytes to move that measured 0.39 to 0.42 ms over loopback on a Ryzen 5 7600X under Windows; a network adds its own delay. Give a worker tasks that run longer than that |
| Sealed links | Sealing passes 550 to 590 MiB/s, measured on a Ryzen 5 7600X. A network of 2.5 Gbit/s is slower than that and one of 10 Gbit/s faster ([figures](../design/LAYERED_EXECUTION/LINK_SECURITY.md#limits)) |
| Queues | A peer's control queue holds 4096 frames; a dispatch that finds it full runs on the master and counts in `send_queue_full`. A worker holds at most `--max-jobs` waiting tasks |
| Tasks of a batch run together | Tasks where one writes a buffer the other reads or writes run in recording order; the others run at the same time |
| Two attempts | A task is offered to workers at most twice per run |
| Inputs travel whole | A task, and a part of a split node, pulls every byte of each buffer it reads, whatever ranges its kernel touches |
| One master | The master does not fail over, and nothing about a cluster survives its process |
| Workers present at compile | A graph compiled before a worker registered does not use that worker for an operation no earlier worker had |
| Same layout on both ends | Frame fields are little-endian on every machine, but buffer bytes cross as they lie in memory, so master and worker must agree on the byte order and layout of your element types |

Defects that are recorded and not yet fixed are in
[the backlog](../backlog/README.md).

## 13. Troubleshooting

Find the line you see. The second column says which side shows it.

| Line | Shown by | Cause and what to do |
| --- | --- | --- |
| `Cluster::attach: the master did not start: the secret is empty and '<address>' is no loopback address` | master, as the message of the error `attach` returns | Load a secret with `SharedSecret::from_file()` into `TCPMasterOptions::secret`, or bind to `127.0.0.1` |
| `Cluster::attach: the master did not start: cannot listen on <address>:<port>: ...` | master, as the message of the error `attach` returns | Another process holds the port, or the address is not one of this machine's. Choose another port or stop the other process |
| `cannot reach master <host>:<port> ...; attempt N, next in M ms` | worker | The master is not running yet, the address or port is wrong, or a firewall drops the connection. A master bound to `127.0.0.1` cannot be reached from another machine: bind it to `0.0.0.0` and give it a secret |
| `worker did not start: the secret is empty and '<address>' is no loopback address` | worker, which exits 1 | Give the worker the master's key file with `--secret-file` |
| `refused a connection from <address>: the connection ended during the handshake` | master | Most often a worker with another secret, or with none; read the worker's log ([Distributed failures](DISTRIBUTED_FAILURES.md)). A port probe looks the same |
| `no session with the master at <address>: it holds another secret` | worker, which exits 3 | The two key files differ. Copy the master's file to the worker again and compare checksums |
| `it speaks another protocol version`, then the peer's version and this build's | both; the worker exits 4 | The two programs were built from different commits. Rebuild both from one |
| `it sent no handshake (HELLO of 32 bytes was due; ...)` | master | A program that is no part of the cluster reached the port. When a worker says the same of a `CHALLENGE`, its `--master` names another server |
| `it did not prove the secret in time` | master | Something connected and did not finish the handshake: a probe, or a worker too slow to answer. For the second, raise `TCPMasterOptions::handshake_timeout` |
| `a newer connection took its place` | master | More than `max_unproved_peers` connections were open before one of them had proved the secret (§12). Find what opens them |
| `as many peers are open as may be (64 peers are open, ...)` | master | Every place is taken. Raise `TCPMasterOptions::max_peers`. The worker tries again |
| `a frame was changed, lost or repeated on its way` | both | Something between the two machines rewrites the traffic, or one of them has bad memory. The worker registers again ([Distributed failures](DISTRIBUTED_FAILURES.md)) |
| `N of M op-tagged nodes will run locally: ...` | master | The counts say why. `no live worker for the op`: no registered worker has that kernel, so check the name on both sides and wait for the worker before the first run. `buffer not shared`: pass every buffer the task touches to `cluster.share()`. `buffer written twice`: the task lists one buffer twice among its writes. `buffer written in part`: it writes only a region of a buffer (§7) |
| No line: `declined` rises and `offloaded` stays 0 with a worker connected | master's statistics | The task's inputs total under 64 KiB, which the default policy keeps local (§8) |
| `worker N sent no frame for more than 5000 ms` | master | The worker hung, or the link dropped packets without closing. If the workers are slow and healthy, raise `liveness_timeout` |
| `task T taken back from worker N: no result within the task deadline` | master | The task had no result and its worker moved no chunk for `task_deadline`, most often because the kernel runs longer. Raise it, or set it to 0 for no bound |
| `task T: input buffer B version V did not arrive` | worker | The pull went quiet for the pull idle timeout. Check the link; on a slow one raise `--pull-idle-timeout-ms` |
| `task T: cannot allocate N bytes for buffer B in memory space S (budget X, in use Y)` | worker | The buffers of one task do not fit the cache, or other programs hold the memory. Space 0 is the host's, which gives at most half of the machine's memory; space 1 is device 0. Raise `--cache-bytes`, or free the device |
| `reading bytes [A, B) of buffer N on device D failed: ...` | master | The device refused a copy: it was lost, or is out of resources. The task runs again; when the line repeats, look at the driver's own message at its end |
| `the result of node "X" from worker N went only partly into a buffer the node also reads ...` | master, as the message of the error `run()` returns | The device refused a copy while the result was written back, so the buffer holds old and new bytes. Write the buffer again before the next run ([Distributed failures](DISTRIBUTED_FAILURES.md)) |
