# pending_tasks

The module keeps the master's table of the tasks out on a worker: what each task waits for, when it
is overdue, and which tasks a lost worker leaves behind. It is an internal module: its headers reach
the modules that name it and the tests, and are never installed. It is built with the distributed
layer, under `SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

It depends on `core` and `transport`, and its source on `task`. It uses nothing from `machine`.

## Public entry points

| Header | Holds |
| --- | --- |
| `pending_tasks.hpp` | `PendingTasks`, `PendingTask` |
| `part_end.hpp` | `PartEnd`, `PartReturn` |

## pending_tasks.hpp

### Who owns an offloaded node

`PendingTasks::insert()` takes the scheduling reference `try_offload()` was handed. From then on
the node leaves through exactly one of `take()`, `take_for_worker()`, `take_overdue()` and
`drain()`, once, and whoever receives the `PendingTask` owns the node and passes it to the sink:
`complete_remote()` after a result, `resubmit()` otherwise. The entry carries the worker and the
output handles as dispatched, so nothing reads the node's lists after dispatch.

Before a resubmit the owner ends the task's transfers with `BufferExchange::forget_task()` and raises
the version of the task's outputs in the shared buffers. `take()` has already made `expects_output()` false for
the task. A chunk that passed that check a moment earlier is either being copied, and `forget_task()`
waits for the copy, which the local run then overwrites, or finds no transfer and is refused. So
nothing writes a buffer once its node may run again. `NodeReturn::resubmit()` of `offload_coordination`
is the one place this sequence lives.

### A task that runs a part

A task inserted with a `PartReturn` runs one part of a split node; the removal hands its owner the
part's index and the `PartEnd` its end goes to, and the owner calls one of its three functions
instead of the offload sink: `complete()` for a part whose outputs arrived whole, `rerun()` for one to
run on this machine, `fail()` for one that ends the run with an error. `PartEnd` is this module's own
port and names no engine type; `SinkPartEnd` in `offload_coordination` implements it over the
scheduler's `PartSink`. All parts of one node write one version of each output,
bumped once when the node completes, so a part's rerun bumps nothing. A part sent again gets a new
task id under the same version: `expects_output()` then refuses every chunk of the abandoned task,
because the fence names (task id, worker, handle, version) and the old id is gone. A whole node keeps
its rule: its outputs are bumped at dispatch and before a resubmit.

### A send that fails after insert

`TaskSender` inserts before it sends. When `Transport::send()` returns anything but `Queued` it calls
`take(task_id, worker)`. If that returns the task, it ends the task's transfers and answers `Refused`:
the dispatcher gives the worker's slot back and declines, and the pool runs the node. If it returns
nothing, a reaper already took the node and will resubmit it, so the answer is `TakenBack` and
`try_offload()` returns true.

### Lost results

A result is lost when a worker's heartbeats stop listing a task it accepted.
`HEARTBEAT.oldest_held_task_id` is the smallest id the worker still holds, or, when it holds none,
the largest id whose result it has handed to its writer plus one. A heartbeat is a control frame
and can overtake the stream that ends with a task's result, and a heartbeat built just before a
dispatch arrived does not list it. One heartbeat is therefore not proof: `take_overdue()` reaps an
accepted task as `LostResult` only after `K_LOST_RESULT_HEARTBEATS` (2) heartbeats in a row
reported an oldest held id above it.

### A task's own deadline

`insert()` takes an optional deadline. When set, `take_overdue()` measures the task against it in
place of `OverdueLimits::task_deadline`, from the later of its dispatch and its worker's last chunk,
as for the cluster's deadline; a deadline of 0 or less sets no bound. The dispatcher passes the
`deadline` of the placement rule that sent the task, so a long task a rule pins is not taken back
at the cluster's limit. `Unacknowledged` and `LostResult` do not read it.
