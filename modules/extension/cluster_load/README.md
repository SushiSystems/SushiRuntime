# cluster_load

The module holds the load of a cluster's workers as a master sees it: the policy that chooses the
worker of a task from their loads, and the statistics that report them. It is built with the
distributed layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is in
`SushiRuntime::Distributed`. Its headers are installed: a program passes its own policy in
`ClusterOptions` and reads `Cluster::statistics()`.

It depends on `core`, `api` and `machine`.

## Public entry points

| Header | Holds |
| --- | --- |
| `offload_policy.hpp` | `OffloadPolicy`, `WorkerLoad`, `LeastLoadedOffloadPolicy` |
| `in_memory_offload_policy.hpp` | `InMemoryOffloadPolicy` |
| `cluster_statistics.hpp` | `ClusterStatistics`, `WorkerSnapshot` |
| `placement_decision.hpp` | `PlacementDecision` and its outcomes `RunOnWorker`, `RunLocally`, `WaitForTarget`, `FailRun` |

## offload_policy.hpp

`pick_by_policy()` of `offload_coordination` offers the policy the registered, alive workers that are
below their `max_jobs` and registered the kernel of the task's operation, under the directory's
mutex. It does not call the policy when no such worker has room, and an answer that names a worker it
did not offer counts as no pick. Workers of one cluster may therefore hold different kernels.

`WorkerLoad::facts` points at the `NodeFacts` the worker sent in `HELLO`: its name
(`facts->name`), operating system, labels and devices. The pointer is not null in a load the
directory builds and is valid only during the `pick_worker()` call, so a policy that keeps a fact
copies it. The facts belong to the connection they came on: a worker that reconnects gets a new
`worker_id` and the facts it then sends, and two workers of one name keep their own. `machine` is a
dependency of this module for that type.

`WorkerLoad::bytes_per_second` is the bandwidth of the output transfers the worker sent,
weighted by `weighted_bandwidth()` of `machine`, and 0 before one; `WorkerDirectory` measures it
from the first to the last chunk of each transfer. `LeastLoadedOffloadPolicy` does not read it.

`WorkerSnapshot::facts` holds a copy of the same `NodeFacts`, so `ClusterStatistics::workers` shows
the facts a policy was offered.

`LeastLoadedOffloadPolicy` is the default. It returns nothing, which runs the task locally, when
the task's inputs total fewer bytes than `min_offload_bytes` (64 KiB unless the constructor is
given another value). It skips a worker whose `free_mem` is not 0 and is below the input size.
Among the rest it picks the lowest cost, in microseconds: `rtt_micros`, plus the input bytes
divided by 1000, plus 1000 per inflight task. The two constants are in
`source/offload_policy.cpp`.

## in_memory_offload_policy.hpp

`InMemoryOffloadPolicy` is the in-memory adapter of `OffloadPolicy`: it picks the first worker it is
offered and counts its calls in `calls()`. The pick depends on the order of the offer alone, so a test
decides it by the order in which it registers workers. It is a test double, not a policy to run a
cluster with.

## placement_decision.hpp

`PlacementDecision` is a `std::variant` of the four places a task can go at dispatch, a closed
set that `OffloadDispatcher::try_offload()` visits in one place:

| Outcome | Carries | The dispatcher |
| --- | --- | --- |
| `RunOnWorker` | `worker_id`, `device_index`, an optional `deadline` | sends `TASK_DISPATCH` with that `device_index`; the deadline replaces the cluster's for the task |
| `RunLocally` | nothing | declines, and the pool runs the task |
| `WaitForTarget` | `until`, `time_point::max()` for a busy target | holds the node in `HeldNodes` until a worker registers, frees a slot or leaves, or `until` passes |
| `FailRun` | an `Error` naming the rule and its target | ends the run through `OffloadSink::fail()`; see `offload_coordination/README.md` |

`OffloadPolicy::pick_worker()` keeps its signature: the dispatcher turns its answer into
`RunOnWorker` on device 0, or `RunLocally` for none, so a policy written before rules works
unchanged. A rule's decision comes from `RulePlacement` of `offload_coordination`.

## cluster_statistics.hpp

`Cluster::statistics()` returns `ClusterStatistics`, which the coordinator assembles from the
brick that causes each count. What each field means to a user is in §9 of the guide.

| Fields | Kept by |
| --- | --- |
| `offloaded` | `OffloadDispatcher` for whole tasks, `WorkerPartRunner` for the parts of a cut node |
| `declined` | `OffloadDispatcher` |
| `send_queue_full` | `TaskSender` |
| `redispatched` | `NodeReturn` |
| `completed_remote` | `ResultSettler` |
| `tasks_reaped_deadline`, `tasks_reaped_unacknowledged`, `tasks_reaped_lost_result` | `ClusterMonitor` |
| `chunks_sent`, `chunks_received`, `transfers_aborted`, part of `stale_writebacks` | `BufferExchange` |
| the rest of `stale_writebacks` | `TransferFrames` |
| `handshake_rejected_auth`, `handshake_rejected_version` | `RefusedConnections` |
| `peers_lost`, `peers_closed_malformed` | `PeerDeparture` |
| `bytes_sent`, `bytes_received` | the transport |
| `alive_workers`, `workers` | `WorkerDirectory` |
| `pending_tasks` | `PendingTasks` |
| `held_nodes` | `HeldNodes` |
