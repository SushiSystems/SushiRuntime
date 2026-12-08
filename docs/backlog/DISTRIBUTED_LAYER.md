# Distributed layer

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-17 | P2 | open | Run a worker's kernels through its scheduler and overlap them | a worker dispatches through its runtime's scheduler, and two dispatches on two devices overlap in a test |  |  |  | 2026-10-24 |
| B-18 | P2 | open | Protect frames after the handshake | every frame is encrypted or carries a MAC |  |  |  | 2026-10-19 |
| B-19 | P2 | open | Cap the peers that have not registered | unregistered connections have a cap of their own below `max_peers` |  |  |  | 2026-10-19 |
| B-20 | P2 | open | Remember every nonce of a connection | `MasterLink` checks every `CHALLENGE` on a connection, the sixth `HELLO` included |  |  |  | 2026-10-19 |
| B-21 | P2 | unmeasured | Measure the per-dispatch allocation and the release observer | the TCP benchmark shows whether `PendingTasks::insert()` needs a pooled entry and the release observer a lock-free test |  |  |  | 2026-10-19 |
| B-22 | P2 | unmeasured | Run the distributed verification | 100 repeats of the TCP fault suite, the TCP rows of the distributed benchmark and an ASan run of the layer have passed |  |  |  | 2026-10-19 |
| B-23 | P2 | open | Read cluster endpoints from a nodes file | a cluster's addresses can come from a file, not only from flags and the environment |  |  |  | 2026-10-19 |
| B-24 | P2 | open | Offer an op recorded on a dynamic-graph region to a worker | the dynamic composer stamps offloadable nodes as `TaskGraph::compile` does |  |  |  | 2026-10-19 |
| B-25 | P2 | open | Release the stopped coordinator at `detach()` | a `detach()` during a run leaves no coordinator installed (QC-84) |  |  |  | 2026-10-19 |
| B-65 | P2 | open | Carry out the runtime's share of layered execution | tasks R1 to R13 of `docs/design/LAYERED_EXECUTION/README.md` are closed |  | `docs/design/LAYERED_EXECUTION/README.md` |  | 2026-10-20 |
| B-120 | P3 | open | Move the distributed tests off Internal::ContextAccess onto the public runtime | No file under tests/extension/distributed names Internal::ContextAccess |  | `tests/extension/distributed/test_distributed.cpp` |  | 2026-11-07 |
| B-121 | P3 | open | Make the TCP transport refuse every send when its control queue bound is 0 | A transport contract row shows the TCP endpoint refuses a send with a bound of 0, as the in-process one does |  | `modules/extension/in_process_transport/README.md` |  | 2026-11-07 |
| B-135 | P2 | open | Find why WorkerBufferCache::accept_chunk faults in memmove under load | SushiAI Medium_ClusterRun passes 50 runs in a row under sa test -j 5, and the cause is named in the fix commit |  |  |  | 2026-11-11 |
| B-196 | P2 | blocked | WorkerBufferCache::accept_chunk faults (0xC0000006) in memmove over InProcessTransport | B-135 is closed and the symptom is gone | B-135 |  |  | 2026-11-11 |
| B-205 | P3 | open | DisconnectEndsAnOpenInputPull hangs 60 s about one run in five; no HELLO on reconnect | a limitation chosen on purpose; the detail file gives the reason |  | `tests/extension/distributed/test_worker_agent/test_worker_agent.cpp` |  | 2026-11-16 |
| B-218 | P3 | open | Send a remote part only the input regions it reads | A worker running a part receives only the bytes of its read regions; a transfer test counts them |  | `modules/extension/buffer_exchange` |  | 2026-12-07 |
