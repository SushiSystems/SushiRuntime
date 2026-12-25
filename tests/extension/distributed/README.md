# distributed tests

The tests of the `distributed` module, mirroring `modules/extension/distributed/`.
`tests/extension/distributed/CMakeLists.txt` builds them into `sr_distributed_test_objects`, linked into `sr_extension_tests` and
`sr_distributed_benchmarks`, built under `SR_BUILD_BENCHMARKS`. `sr test` runs them with the rest;
`sr run sr_extension_tests -- --gtest_filter='<pattern>'` runs one program alone.

A benchmark is a `Benchmark_` suite. It prints its figures and passes or fails nothing; `sr bench`
runs it. The correctness promises live in the sized tests of `test_*.cpp`.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## Helpers

The headers below are shared by tests of this module only, so they sit in this folder.

| Header | What it does |
| --- | --- |
| `tcp_fault_proxy.hpp` | A loopback proxy that stalls, cuts, throttles or truncates a link; see `test_tcp_faults.cpp`. |
| `stream_editor.hpp` | `StreamEditor`, what a proxy asks to change the bytes on their way. |
| `frame_tamperer.hpp`, `tamper_order.hpp` | `FrameTamperer`, a `StreamEditor` that changes, drops or repeats a single sealed frame, and `TamperOrder`, by which a test tells it to. |
| `raw_peer.hpp` | `RawPeer`, a bare socket that writes and reads frames without a seal and can run one side's handshake. |
| `foreign_bytes.hpp` | What the other end sends when it speaks another protocol: a web browser's request, or a frame of another version. |
| `impostor_messages.hpp` | The `HELLO` and the `CHALLENGE` of an end that does not know the secret. |
| `test_tcp_transport/sealed_link.hpp` | The secret both ends know in the tests of `TCPTransport`. |
| `test_distributed/usm_floats.hpp` | `USMFloats`, shared memory a cluster can borrow, and the checks that read it. |
| `test_distributed/local_worker.hpp` | `LocalWorker`, a real worker with a runtime of its own. |
| `test_distributed/vector_add.hpp` | The vector-add operation, its kernel, its task and `eventually`. |

## benchmark_cluster.cpp

The benchmark measures the round trip of an offloaded task: dispatch, the worker's pull of the
input, the kernel, the output chunks written back into the master's buffer, and the result. It
is built only with `SR_ENABLE_DISTRIBUTED`. Master and workers run in one process, each worker a
`WorkerAgent` on a runtime of its own. The kernel writes each input element plus one, and every
task is recorded with `record_registered_task`, so the local fallback is the same kernel. The policy
is `LeastLoadedOffloadPolicy(0)`, which offloads a task whatever its size.

Each case runs once untimed, which pays the first touch of the buffers and the worker's cache
allocation, then five timed runs, of which the median is reported. Before a run the inputs are
rewritten and bumped, so a worker pulls them again instead of reading its cache. The timed
region is the `run()` call alone: the refill, the graph build and the check of the outputs stay
outside it.

`Benchmark_DistributedOffload.OffloadRoundTripThroughput` runs 256 independent tasks of 256 floats each on two workers over
the in-process fabric. It prints milliseconds per run, microseconds per task, tasks per second,
the dispatches offloaded and taken back in the timed runs, and the kernels each worker has run
since it started, which is the split the policy made. It also prints whether every output matched
the reference.

`Benchmark_DistributedOffload.RoundTripByBufferSize` runs one task with one input and one output of 64 KiB, 4 MiB and 64 MiB,
first over the in-process fabric and then over TCP on a loopback port the OS chooses, with one
worker. It prints milliseconds per round trip and MiB per second, counting the input going out
and the output coming back. It prints, for each case, whether the outputs matched and how many
dispatches were offloaded and taken back.

Neither suite sets a bar. That an offloaded task writes the right output, over the in-process
fabric and over TCP, and that a registered task is offloaded, are held by
`Medium_DistributedE2ETest.OffloadVectorAddRoundTrip`, `OffloadOverTCPLoopback`,
`FanOutAcrossTwoWorkers` and `RegisteredTaskRunsWithAndWithoutAWorker` in
`test_distributed/test_offload.cpp`.

## test_distributed/

The files run offload end to end on a real SYCL device, with a master and its workers in one
process. Most tests use a real `WorkerAgent` on the in-process fabric; the tests that need a worker
to misbehave use `ScriptedWorker`, the in-memory worker endpoint of the `scripted_worker` module.
Every test skips when SYCL reports no device. The master is the program's one runtime,
`TestSupport::RuntimeEnvironment::runtime()`; a test attaches its cluster to it. A dropped handle
leaves its master attached, so the next attach displaces it, and a test that reads the runtime with
no master first attaches and detaches one. A runtime of its own is kept by each in-process worker,
by the CPU-only master of the device rule test, by the second runtime of the two attach refusals,
by the TCP fault fixture and by `ClusterHandleOutlivesRuntime`, which destroys its runtime.

Float buffers hold whole numbers below 2^24, which float addition keeps exact, so `K_TOLERANCE` is
0 and a comparison is an equality. No test sleeps: a condition with no event to wait on is read
again by `eventually`, which yields between reads, until it holds or `K_WAIT` (10 s) passes.

No test of the folder reads `RunReport::tasks_offloaded_to_network`. That it counts the dispatches of
one run is held by `OffloadedCountIsOfThisRun` in
`tests/surface/api/graph/plumbing/test_step_driver/test_step_driver.cpp`.

### `usm_floats.hpp`, `local_worker.hpp`, `vector_add.hpp`

`USMFloats` owns one shared USM allocation, borrowed in a runtime, and frees it; `expect_elements`
and `expect_sum` read it. `LocalWorker` owns a worker's `Runtime` and its `WorkerAgent`.

`vector_add.hpp` holds the operation most tests send. The kernel takes `span<const BufferView>` and
reads the element count from the output's `size_bytes`. Each registry counts its kernel's runs in an
atomic the test owns, which is how a test tells a remote run from the local fallback. `add_vec_add`
adds the op-tagged task with a fallback lambda that computes the same sum, and `add_local_fill` adds
a task with no operation, which no worker can run.

A run whose end a test waits for goes on a `BackgroundRun` (`tests/support/background_run.hpp`),
which calls `run()` on its own thread and keeps whether it succeeded. A test waits for it at most
`K_WAIT`, so a run that never returns fails that test and the suite goes on; that run is detached,
not joined.

### test_offload.cpp

One task, or two on two workers, goes through the whole chain: `prepare`, dispatch, the buffer
pull, the kernel on the worker, the output chunks and the completion.

| Test | What it proves |
| --- | --- |
| `OffloadVectorAddRoundTrip` | The kernel ran on the worker, the fallback did not, and the output is the sum. |
| `FanOutAcrossTwoWorkers` | Two tasks run on two workers. The test asserts the total of the two run counters, not a split: which worker gets which task depends on timing. |
| `OffloadOverTCPLoopback` | The same over TCP. The test binds `TCPMasterOptions` defaults (127.0.0.1, port 0) and reads the port from `local_endpoint()` after `attach`. |
| `LocalWritesRaiseTheVersionAndCostOnePull` | One offloaded read puts version 1 of a shared buffer in the worker's cache. One or two local tasks with no operation then rewrite the buffer, one row each, and a second offloaded read follows. The version rises by the number of writes, `chunks_sent` doubles, so the worker pulled once for all the writes, and the output holds the last write's bytes. This is the optimizer-then-replica step of a training run. |
| `ARetiredHandleIsUnsharedAndReleasedOnTheWorker` | Three borrowed buffers are shared and one offloaded add puts them in the worker's cache. When they leave their scope their handles are retired: the cluster gives the first one no buffer handle, and `eventually` the worker's cache holds no bytes and its eviction count has risen. That shows the master unshared each buffer from its retire notification and sent `BUFFER_RELEASE`. |
| `PolicySeesWorkerFactsAcrossReconnect` | An `InMemoryOffloadPolicy` picks the first worker it is offered. A `ScriptedWorker` named `rack-7-gpu` registers with the labels `zone=a` and `tier=fast`, one GPU and one CPU, runs one offloaded task and leaves. A second one registers under the same name with `zone=b` and runs a second task. The policy must have been called twice, and each time the listed facts hold the name, system, labels and devices (kind, name, memory) that worker sent, the second with `zone=b`. |
| `FluentClusterOffload`, `FluentDistributedStateParity` | The fluent surface builds the same offload. A `State` swaps its two allocations every step, so its handles are resolved at each dispatch; `evolve_distributed_state` runs 4 and 5 steps, which leave the result in different allocations, and both must match `seed[i] + steps * (i % 7)`. |
| `Regression_ABatchWaitsForTheNodeAStepHasOut` | The same `State` evolves by a `RunBatch` of 5 steps. A batch that began a step while the node of the one before was at the worker would rearm a plan in use, and the values would differ. |
| `DynamicStateBumpsTheLiveBufferAfterSwap` | A distributed `State` runs two steps with no worker attached, so both complete locally: the first writes one allocation, the second the other. Both versions must rise, and by the same amount. A master that bumped the list recorded at compile time would raise one version twice and leave the other. |
| `RegisteredTaskRunsWithAndWithoutAWorker` | `record_registered_task`, called through `Graph::extend()`, records the vector-add with no lambda. Run with no cluster, the master's own registry runs the kernel once. Run with a worker, the worker's registry runs it once and the master's not at all. Both outputs must be equal. |
| `DeviceBuffersReachAWorkerAndItsOutputReturns` | The master drives the CPU device and keeps Device memory on guarded pages, so a host access to it outside a kernel or a runtime copy ends the process; a machine with no SYCL CPU device skips the test. Three `Device` buffers are shared, the worker pulls two of them, adds them and streams the third back; the sum is whole and the local fallback never ran. |

### test_attachment.cpp

The tests hold what a `Cluster` handle does to its runtime: attach, share, detach and stop.
`was_never_started` starts a transport once with a `RecordingTransportEvents` and stops it. The
start answers `Ok` only for a transport nothing started before, so a test uses it to show that a
refused `attach` left its transport alone.

| Test | What it proves |
| --- | --- |
| `ClusterDetachAndDisplacement`, `ClusterHandleOutlivesRuntime` | `detach()` leaves `offload()` null and a second call does nothing. A later `attach()` displaces the installed master, and the displaced handle's `detach()` leaves the new one installed. A handle that outlives its context still answers `alive_workers()` and `offloaded()`. |
| `StopResubmitsPendingNodes` | An `Accept` worker holds the only task while `execute()` waits. The test calls `stop()` on the installed coordinator. The run must return with the local result, `redispatched` must be 1 and `pending_tasks` 0. |
| `TryOffloadAfterStopRunsLocally` | `compile()` builds the plan while a real worker is registered, so its node is offloadable. The coordinator is stopped before the run. The worker's kernel must not run, `offloaded` stays 0, `declined` rises and the result is the local one. |
| `AttachStartFailureLeavesNothingInstalled` | `attach` on an `InProcessTransport` that was started before must return an error carrying the message a second `start()` gives, and leave `offload()` as it was before the attach. A second `attach` on the same context must then succeed. |
| `RefusesAnEmptySecretOnAnAddressOthersReach` | A `TCPTransport` master bound to `0.0.0.0` answers `SecretMissing`, so `attach` with an empty secret must return an error that says how to load one and leave that transport unstarted. With a 32-byte secret a transport of the same options attaches and is started. |
| `AttachOnAStartedTransportIsRefused` | Finding QC-35. One master is attached on an in-process transport, then a second context attaches on the same transport object. The transport answers `AlreadyStarted`, so the second `attach` must return an error and leave its context without a coordinator, and the first context's coordinator unchanged. |
| `AttachOnAStartedTransportLeavesTheFirstMasterServing` | A worker started after that refusal must still register with the first master within 10 s, which it cannot when the failed attach stopped the transport. |
| `DetachedClusterReportsNoWorkers` | Finding QC-36. Two real workers register, and the master supports the vector-add. After `detach()`, `wait_for_workers(2, 100 ms)` must be false, `alive_workers()` 0 and `supports()` false, and a copy of the handle must read both gauges as 0 and an empty worker list. The 100 ms is the limit of a wait that must fail, so the test does not depend on how long it takes. |
| `AttachIsRefusedAndDetachDeferredDuringARun` | Finding QC-84. An `Accept` worker holds the only task while `execute()` waits on another thread, so a run is in flight. `attach` on that context must return `InvalidState` before it calls `start()` on the new transport, and the installed coordinator, its worker and its pending task must be as they were. `detach()` must then stop the master, which returns the task and ends the run with the local result, and leave the coordinator installed. A second `detach()` after the run must remove it. |
| `Regression_ADetachedClusterEndsItsWorkerInOrder` | A real worker over TCP on this machine, with reconnecting off, ends as `WorkerEnd::MasterLeft` when the master detaches. `peers_lost` stays 0 and neither side logs a WARN. |
| `Small_ClusterAttach.AHostRuntimeIsRefused` | `attach` on a runtime `Runtime::create_host()` made returns `Unsupported` before it calls `start()` on the transport. |
| `MovedFromHandleStillNamesTheMaster` | Finding QC-120. A handle is move-constructed and move-assigned from. The sources must still answer `alive_workers()` and `offloaded()`. `detach()` through the first source must leave `offload()` null and close `wait_for_workers(0, 0 ms)` on the other two handles, which shows that all three name one master. |
| `RefusesATimeoutBelowOneMillisecond` | Finding QC-38. `attach` with `liveness_timeout` of 0 and with `handshake_timeout` of 0 must each return a message that names the option and its value, before `start()` is called. `attach` with a `task_deadline` of 0 and both timeouts at 1 ms must succeed. The setter `Cluster::liveness_timeout` is tested in `test_cluster.cpp`. |
| `ShareStopsOnAPlannedHandle` | `Cluster::share` on a handle the runtime places stops the process for both overloads of Buffer and for State. The line names `Cluster::share(buffer)` or `Cluster::share(state)`, and the residency. |
| `ShareRegistersABufferAndAState`, `ShareSkipsAnEmptyHandle`, `ShareRegistersAHostResidentBuffer` | `Cluster::share` returns its argument for a named Buffer and a named State, and each shared allocation, both fields of the State among them, then has a handle in `buffer_handle()`. A moved-from handle that owns nothing is skipped, and a buffer nobody shared has no handle. A buffer of `Host` residency is registered too. |
| `WorkerAgentSealsItsRegistry` | Finding QC-37. A registry is open until a `WorkerAgent` is built with it and sealed from then on, before `start()`. The refusal of a registration on a sealed registry is held by `test_kernel_registry.cpp`. |

### test_worker_loss.cpp

The tests hold how a run ends when the worker of a task fails it, falls silent, dies or answers for
an old version.

| Test | What it proves |
| --- | --- |
| `WorkerDeathFallsBackToLocal` | A `FallSilent` worker takes the dispatch and stops answering. With a liveness timeout of 300 ms the master closes it and resubmits the task, which finishes locally. Until the dispatch the worker answers pings, so it cannot be closed early on a slow machine. |
| `StaleWritebackIsFenced` | An `Accept` worker holds the dispatched task. The test first streams an output chunk at the dispatched version minus one, filled with 999, and waits for `stale_writebacks` to reach 1; the output must still hold 7. It then streams a chunk at the dispatched version, filled with 42, followed by a succeeded `TASK_RESULT`. The run must return with 42 in the output, one chunk received, one refused and nothing resubmitted. |
| `AWorkerKilledMidRunIsRecoveredWithUndisturbedBytes` | The test first runs `a + b` on a real worker and keeps the output bytes. It then runs the same graph on fresh buffers with an `Accept` worker, which streams the whole output at the dispatched version, filled with 999, and is killed with `kill()` once `chunks_received` reaches 1, before any result. The master's `ProducerTable` names the dispatched node as the producer of that version, the task is returned to the scheduler and runs again locally. The run must return, `redispatched` must be at least 1, and the output bytes must equal the undisturbed run byte for byte. |
| `LostBufferPushIsRedispatchedAndTheRunReturns` | The fault policy drops every `BUFFER_CHUNK` from master to worker, so no input arrives. With a pull idle timeout of 200 ms the worker reports `InputUnavailable`; the master resubmits, and after the attempt cap the task runs locally. The kernel must not have run on the worker. |
| `AttemptCapDoesNotOutliveTheRun` | A `Fail` worker fails every dispatch. One graph is compiled once and runs twice. In each run the worker must receive `K_MAXIMUM_OFFLOAD_ATTEMPTS` dispatches before the task runs locally, so the second run proves the cap of the first did not pin the node. `declined` rises by one per run and `redispatched` by the cap. |

### test_placement.cpp

The tests set one rule named `pin` that matches the class `test.pinned` with the key 7, and record
one node of that class and key. The workers are `ScriptedWorker`s whose facts list a CPU, then a
GPU. A wait is observed through `ClusterStatistics::held_nodes`, never through a sleep.

| Test | What it proves |
| --- | --- |
| `RulePinsANodeToTheWorkerItNames` | With a decoy worker registered first, a rule for `machine_name` `rack-7-gpu` and `device_kind` GPU sends the node to that worker with `device_index` 1, and the decoy gets nothing. |
| `RulePinsANodeToTheWorkerItsLabelNames` | The same with `machine_label` `zone=b` and `device_index` 1. |
| `WaitHoldsTheNodeUntilTheWorkerRegisters` | Under `Wait`, with no worker, the node is held; the named worker registers and gets the node on device 0. The bound is `K_WAIT`, so only a hang reaches it. |
| `WaitRunsTheNodeLocallyOnceTheBoundPasses` | Under `Wait` with a 30 ms bound and no worker, the run returns no sooner than the bound, the master computed the sum, and nothing was offloaded. |
| `FailEndsTheRunNamingTheRuleAndTheTarget` | Under `Fail`, with no worker, `run()` returns `InvalidState` whose message names the rule `"pin"` and `machine "rack-7-gpu"`; the output stays unwritten and nothing is offloaded. |
| `FailEndsTheRunOfANodeThatCannotTravel` | A rule under `Fail` sends a node with no operation to a live worker. `run()` returns `InvalidArgument` whose message names the rule and says the node names no operation, and the output stays unwritten. |
| `LocalRunsANodeThatCannotTravelAndWarnsOnce` | The same node under `Local` runs on the master, and exactly one WARN names the rule, the node and the reason. |
| `Regression_ARuleDeadlineReapsBeforeTheMonitorPeriod` | A silent worker holds a node whose rule sets a 50 ms deadline, while the cluster's own timeouts leave the monitor a 250 ms period. The node must be back within 150 ms of its deadline, 50 ms before the first periodic pass. |
| `BusyTargetRunsBothNodesOneAfterTheOther` | A worker whose `max_jobs` is 1 gets the first of two pinned nodes; the second is held, then dispatched to it once the first result frees the slot. Both outputs hold what the worker wrote and nothing was redispatched, so neither ran on the master. `ScriptedWorker::limit_jobs()` sets the limit `REGISTER` reports. |
| `UnmatchedNodeIsPlacedByThePolicy` | A rule for another key leaves the node to an `InMemoryOffloadPolicy`, which is called once, and the dispatch carries device 0. |
| `Regression_ADeviceOnlyRuleTheMasterLacksOffloads` | A master built on CPU devices only, under a rule with `device_kind` GPU and no machine part, sends the node to the worker with a GPU, on its `device_index` 1. Skipped when SYCL has no CPU device. |
| `Regression_ARegionsNodeInAScopeReachesTheNamedWorker` | A task recorded in region 0 of a `DynamicGraph`, inside the scope a rule matches, reaches the worker the rule names, on device 1. |

### test_message_faults.cpp

The file is a soak test in the style of Jepsen. It runs an offload graph under a seeded fault
policy and a nemesis thread, which between them drop, repeat, park, reorder and partition frames.
It asserts determinism under faults: whatever the schedule, every output must end equal to a
fault-free run (`out == 2 * in`). It also asserts liveness: `execute()` must return.

The runtime is an offload accelerator with one authoritative writer, the master. For that model
the determinism check stands in for a linearizability check and costs far less.

`DeterminismUnderRandomFaults` calls `run_one_scenario` once per seed. Two workers register before
any fault is injected, so the scenario exercises recovery at task time. The master runs with a
liveness timeout of 250 ms and a task deadline of 300 ms, the workers with a heartbeat of 40 ms and
a pull idle timeout of 120 ms. The graph runs on a `BackgroundRun` with a limit of 30 s. When the
limit passes, the scenario stops the coordinator, which returns every node it holds, and reports
the hang. Before the outputs are read, the nemesis heals the fabric, both workers stop and the
cluster detaches. From then on no thread writes an output.

`seeded_faults` drops 8 frames in 100, repeats 4 and parks 8. The fabric calls a policy from
several threads with no lock held, so the policy locks its own random source. `Nemesis` installs
the policy and runs a thread that flushes parked frames in a shuffled order every 25 ms and, one
pass in eight, cuts one worker's link for 60 ms. The two intervals pace the faults; the thread
waits on a condition variable, so `heal()` ends it at once.

`RegistrationSurvivesItsLostFrames` has two rows, and `drop_first_of` drops the first frame
of each type a row lists. In the first only the first `WELCOME` is lost: the master has registered
the worker by then and the worker has not heard it. In the second the first `REGISTER` is lost as
well. The worker sends `REGISTER` again after each heartbeat interval, so it must register; the policy
must have dropped exactly the listed frames, and the task that follows must run on the worker.

### test_tcp_faults.cpp

The file runs a master and a worker in one process over TCP on `127.0.0.1` and breaks the link
between them. The master is a `Cluster` on a `Runtime` and binds port 0; the test reads the
port back after `attach`. The worker is a `WorkerAgent` on a second runtime with one kernel, which
writes each input byte combined with 0x5a to the output. Every wait is on a condition and bounded at
60 s: a socket read, `wait_for_workers`, `wait_for_end`, a future, or the file's own `eventually`,
which reads a statistics counter every 2 ms. A peer that breaks the protocol is a `RawPeer`.

`TCPFaultProxy` listens on a free loopback port and forwards each accepted connection to the
master, with one pump thread per direction. `set_fault` gives a direction one of five faults:
`Pass`, `Stall` (hold every byte and the end of the stream), `Cut` (close every connection and
refuse new ones), `Throttle` (a number of bytes per second) and `Truncate` (forward a number of
bytes, close, then act as `Cut`). Each fault is one rule in `K_FAULT_RULES`, and the pump asks the
table. The proxy uses `Socket` and `Listener` of the module, so it holds no platform check.
`retarget` sends later connections to another master. A `StreamEditorFactory` given to it makes one
editor per connection and direction, which sees the bytes before the fault rule does.

| Test | What it proves |
| --- | --- |
| `StrayConnectionTakesNoSlot` | Finding DIST-04. A connection that never sends `HELLO` stays open while a worker registers. The master closes it after the 500 ms handshake timeout without sending it a byte, and it counts neither as a worker nor as a peer lost. |
| `GarbageBytesClosedMasterLives`, `V1FrameRejected` | Finding DIST-15. A raw socket opens with a web browser's request, or with a version 1 frame (a 32-bit length and a type byte). The master closes the connection with no reply and counts neither a malformed peer nor another version. A worker then registers, and in the first test a task runs on it. |
| `OversizedLengthClosesPeerNotProcess` | Finding DIST-16. A raw socket proves the secret, then sends a header that announces 1 MiB plus one byte. The master closes it, `peers_closed_malformed` reaches 1, and a worker then registers and runs a task. |
| `AWorkerWithAnotherSecretEndsRejected` | Finding DIST-03. A worker with another secret ends with `RejectedAuthentication`: it checks the master's proof first and sends no `PROOF`. |
| `WrongProofClosesTheConnectionAndIsCounted` | A raw peer answers `CHALLENGE` with a proof of zeros. The master closes it without an answer, `handshake_rejected_auth` is 1 and no worker is registered. |
| `EachConnectionOfAnotherVersionIsToldSoAndCounted` | Finding DIST-06. Two connections open with a `HELLO` of version 2. Each gets a `REJECT`, and `handshake_rejected_version` is 2. |
| `Frames/Medium_DistributedTcpRelayTest.ASpoiledFrameEndsTheLinkAndTheWorkerRegistersAgain` | Six rows: a relay changes, drops or repeats one sealed frame, once on its way to the master and once on its way to the worker. Each time the connection ends, `peers_lost` is 1, and the worker registers again and runs a task. `peers_closed_malformed` is 1 for a frame of the worker and 0 for a frame of the master, which the worker refuses. |
| `MasterKilledWorkerSurvivesAndReconnects` | Findings DIST-01 and DIST-07. The proxy cuts the link and the master is detached. A second master attaches on another port and the proxy is retargeted. The worker registers with it, counts one reconnect, and a task runs on it. |
| `WorkerCutMidChunkTaskFinishesLocally` | The proxy closes the link 100 000 bytes into a 1 MiB input sent in 64 KiB chunks, and the worker does not reconnect. The kernel never runs, the master takes the task back and the local fallback writes the output. `peers_lost` and `redispatched` are both 1 as soon as the run returns, because the master raises them before it hands the node back. |
| `StalledLinkReapedThenWorkerRejoins` | Finding DIST-05. With a 300 ms liveness timeout the proxy holds every byte until the master has reaped the worker. The test raises the timeout to 60 s and lets the bytes pass; the worker registers again on a new connection and runs a task. |
| `LinkStalledMidTransferLostAtLivenessClose` | A 32 MiB input is throttled to 8 MiB/s and the proxy stalls the link once 1 MiB has passed. The master's write idle timeout is 10 minutes, its liveness timeout 2 s and its task deadline 0, so only the liveness close can end the wait. By then the writer has waited in one socket write for longer than the connection's 1 s linger, so `close()` shuts the socket: the peer is lost, the task is resubmitted and the local fallback writes the output. |
| `ThrottledTransferKeepsWorkerAlive` | Finding DIST-05. An 8 MiB input crosses at 4 MiB/s under a 500 ms liveness timeout, which takes about 2 s; the test checks that it took at least 1.5 s. No worker is lost and no task is reaped, because every chunk and every heartbeat counts as a sign of life. |
| `ManyChunkBufferCrossesIntact` | Finding DIST-12. 1 MiB goes to the worker and 1 MiB comes back at `chunk_bytes` 4 KiB: 256 chunks each way, no abort and no stale writeback. |
| `DispatchReturnsWhilePeerStalled` | Finding DIST-14. While the proxy holds every byte, a graph with one offloadable node and one native node is started. The native node runs, `offloaded` reaches 1 and the task stays pending; the run ends on the worker once the bytes pass. |

## test_worker_agent/test_work_sharing.cpp

The file runs a split node over a `Cluster` on the in-process fabric, with parts here and on workers.
No hook places a part: the test seeds each runtime's profile store through
`ContextAccess::context(rt).partitioning().profiles().seed()` before sharing is on, and
`size_split()` sizes the parts from those profiles. Each master is a runtime of its own, because a
store takes one seed. A master with one device still partitions, because `graph_partition.cpp`
counts a linked worker's devices among the executors. The first device of each runtime runs
10^10 operations a second and every other device none; a node costs 4 * 10^10 operations over 1024
units, so a part costs seconds and microseconds of link latency cannot move a cut. A real worker is a
`WorkerAgent` on `Runtime::create()`, seeded before its agent is built, since `REGISTER` carries its
store's profiles. A worker built with an empty `KernelRegistry` has no part kernel. A `ScriptedWorker` reports one CPU, which the master prices by `default_profile()`
at the same 10^10. Part kernels submit to the queue they are handed and count their runs. Expected words are computed
by hand: the band node writes `8 * i + 3` from an input of `7 * i + 3`, the updating node adds that
input to an output that held `5 * i + 11` and leaves `12 * i + 14`, and the fold leaves 3669504 in word
0.

| Test | What it proves |
| --- | --- |
| `Small_WorkSharingClusterPremise.EqualSpeedsAndAnUnmeasuredLinkCutTheAxisInHalves` | The premise of the mixed tests: a local executor and a worker behind `K_UNMEASURED_LINK_BYTES_PER_SECOND`, both at 10^10, cut at 512. |
| `Small_WorkSharingClusterPremise.AMuchSlowerMasterLeavesEveryPartToTheWorkers` | The premise of the all-remote test: a master at 10^6 gets no unit and two workers take 512 each. |
| `Medium_WorkSharingCluster.ALocalAndARemotePartWriteTheBytesOfTheWholeRun` | One local and one worker part ran, once each, and the output holds the whole run's words. |
| `Medium_WorkSharingCluster.AMasterWithOneLocalDeviceAndAWorkerPartitions` | A master built over one CPU device and one worker cut the node between them: one part ran on each and the output is whole. It skips where the filter does not leave exactly one device. |
| `Medium_WorkSharingCluster.PartsOnlyOnWorkersWriteTheBytesOfTheWholeRun` | With a slow master and two workers, both parts ran on workers, none here, and the output is whole. |
| `Medium_WorkSharingCluster.Regression_ThePartsOfACutNodeCountAsOffloaded` | A node cut into two parts for two workers counts 2 in `offloaded` and 2 in `completed_remote`. |
| `Medium_WorkSharingCluster.Regression_ANodeOverABufferThatWasNotSharedRunsWholeOnThisMachine` | With an output the cluster does not share, the node is not cut: no part kernel runs here or on the worker, and the output is whole. |
| `Medium_WorkSharingCluster.Regression_AWorkerThatComesAfterARunGetsAPartOfTheNext` | A dynamic graph ran whole with no worker; after one registers, the next run gives it one part and keeps one here. |
| `Medium_WorkSharingCluster.Regression_AGraphBuiltForAWorkerThatWentRunsWholeOnThisMachine` | A static graph with a part on a worker runs whole here once the worker has left, no part being handed back, and the run after that builds nothing. |
| `Medium_WorkSharingCluster.Regression_ARemotePartThatUpdatesAnOperandStartsFromItsOldWords` | A node adds its input to its output, half here and half on a worker, and both halves hold the old words plus the input. The output is reset and the graph runs again with the same result, so the worker does not start from the words it wrote before. |
| `Medium_WorkSharingCluster.AFoldReadsTheRemotePartialAndLeavesTheWholeSum` | The fold read the worker's partial at word 512 (2752256) and the local one at word 0, and left the whole sum. |
| `Medium_WorkSharingCluster.APartAWorkerHasNoKernelForRerunsHereAndTheWorkerGetsNoMoreParts` | A real worker with no part kernel answers its part with `PartUnsupported`, counted once in its statistics and never as `UnknownOperation`; the part reruns here and the output is whole. A second run leaves it whole and the worker's count stays at one. |
| `Medium_WorkSharingCluster.APartOfALostWorkerRerunsHereAndTheBytesAreWhole` | A scripted worker holding a part is killed; the part runs here, two local runs in all, and the output is whole. |
| `Medium_WorkSharingCluster.ASuccessorOfAMixedNodeReadsEveryShare` | A copy node after the mixed node reads the whole output, so it started after both shares landed. |

## compile_distributed_log_category.cpp

The file includes `distributed_log_category.hpp` alone, so the header carries every include it needs.
The header holds a constant, which has no behaviour of its own to test.

## test_registered_task/test_nested_run_probe.cpp

The file probes whether a registered kernel may run a compiled graph from inside its own body, as
SushiAI's replica does with a whole compiled step; the nested-run rule is in
`docs/design/LAYERED_EXECUTION/README.md`.
The kernel runs a one-task graph, `out = 2 * in`, and records how its `Graph::run()` ended. A worker
runs each dispatch as a task of its runtime's run, and the master runs a local fallback as a task
of its own run, so in both places the kernel's body is inside a run. Every master run goes through
`BoundedRun`, which fails a test after 10 s instead of hanging it. The task names its buffers as
`TaskBuffer`s with the handles the cluster shares, so the offload reaches the worker. The master runs on the program's
one runtime; the worker's runtime and the second runtime are made once for the program, on first
use, by the fixture.

| Test | What it proves |
| --- | --- |
| `WorkerKernelRunningAGraphOfItsOwnRuntimeIsRefused` | On a worker, the nested `run()` on the worker's own runtime returns `InvalidState`, the inner output stays unwritten, the dispatch still succeeds. |
| `TheWorkerRuntimeIsUsableAfterTheRefusal` | After that refusal the same graph runs on the worker's runtime and writes the right output. |
| `WorkerKernelRunsAGraphOfASecondRuntime` | On a worker, a graph built on a second `Runtime` of the process runs to its end and writes the right output. |
| `MasterFallbackRunningAGraphOfItsOwnRuntimeIsRefused` | On the master, the same refusal, with the task's body run locally. |
| `TheMasterRuntimeIsUsableAfterTheRefusal` | After that refusal the same graph runs on the master's runtime and writes the right output. |
| `MasterFallbackRunsAGraphOfASecondRuntime` | On the master, a graph of a second `Runtime` runs to its end and writes the right output. |

## test_shared_secret.cpp

The tests need no hardware and no network. They cover `SharedSecret`; the keys and the proofs it feeds
are tested in `tests/extension/link_security/`.

| Test | What it proves |
| --- | --- |
| `ScratchFile` | `ScratchFile` writes a file into a temporary folder named for the running test and removes the folder when the test ends. The `SharedSecret` tests read their secrets from such files: 31 bytes must be refused with the file name and the length in the message, 32 bytes must be accepted byte for byte, and a missing file must be refused with its path in the message. A move empties its source and a clone keeps it, each its own small test, as does the refusal of 31 bytes given in memory. |

## test_tcp_transport/

The files run `TCPTransport` on `127.0.0.1` with port 0. Every wait is for a recorded event, with a limit
of 10 s that only a hang reaches.

### test_tcp_transport.cpp

The file runs the `TransportContract` suite of `tests/support/transport_contract.hpp` on `TCPTransport`
and adds the promises of its own. The contract is one typed suite with one case
per promise; `tests/extension/in_process_transport/README.md` lists the cases and the in-process
instantiation, which runs small. `Medium_TCPTransport` instantiates `TransportContract` and
`ThreadedTransportContract` on two rigs: `TCPOpen`, whose ends hold no secret, and `TCPSealed`, whose
ends hold the same one.

| Test | What it proves |
| --- | --- |
| `Medium_TCPTransport/TransportContract` and `ThreadedTransportContract` | Every case of the contract holds over loopback sockets, with sealed frames and without. |
| `Medium_TCPTransportStreams.ControlFrameOvertakesStream` | A stream of 8 chunks holds its second chunk until the test has queued a control frame. The control frame must arrive after at most 2 chunks, and the chunks must arrive in order with the last-chunk flag on the eighth only. |
| `GatedSource` | `GatedSource` is the stream of that test. Its wait stands in for a writer that is busy with one chunk; a production `FrameSource` never waits. |
| `Medium_TCPTransportLimit.AWorkerAboveTheLimitIsToldTheMasterIsBusy` | On a master with `max_peers` of 1 a second worker proves the secret and reads one `REJECT` of reason `Busy`; the master reports it as refused and never as connected. |
| `Medium_TCPTransportLimit.AWorkerTakesThePlaceOfALostPeer` | Once the first peer is gone the next worker is taken. |
| `Small_TCPTransportOptions.AMasterThatCannotListenRefusesToStart` | A master with no address to bind, or with `max_peers` or `max_unproved_peers` of 0, answers `InvalidArgument` and opens nothing. |
| `Small_TCPTransportOptions.AWorkerWithoutAMasterRefusesToStart` | A worker whose master has no host or a port of 0 answers `InvalidArgument` and makes no attempt. |
| `Hosts/Small_TCPTransportReach.AnAddressOthersReachNeedsASecret` | One row per host: `0.0.0.0`, `::`, an address of a network and a name that only starts like a loopback address. Neither a master nor a worker starts with an empty secret, and the message names the host. |

### test_unproved_connections.cpp

The test plays the other end of a master's socket through `RawPeer`.

| Test | What it proves |
| --- | --- |
| `Medium_UnprovedConnection.SilentOnesThatFillEveryPlaceKeepNoWorkerOut` | On a master with two places for unproved connections, two silent ones are open when a worker comes. The worker connects, and the oldest silent one is closed as `PlaceTaken`. |
| `Medium_UnprovedConnection.ASilentOneIsClosedAtTheLimit`, `OneThatSendsAByteAtATimeIsClosedAtTheLimit` | A connection that sends nothing, and one that sends a `HELLO` one byte every 50 ms, are closed as `TimedOut` before they are through. |
| `Medium_UnprovedConnection.OneWithAWrongProofGetsNoAnswer`, `OneWithBytesThatOpenNoFrameGetsNoAnswer` | A wrong proof and a web browser's request close their connections without a byte in return, as `WrongProof` and `NotAHandshake`. |
| `Medium_UnprovedConnection.OneOfAnotherVersionIsToldTheMastersVersion` | A `HELLO` of version 6 is answered with a `REJECT` that names this build's version, and the refusal names the peer's. |

### test_connecting_worker.cpp

The test plays the master on a bare listener. The worker tries again 10 ms after a failure.

| Test | What it proves |
| --- | --- |
| `Answers/Medium_WrongAnswer.EndsAWorkerThatNeverHadAMaster` | One row for a proof of another secret, a `REJECT` of another version and bytes that are no frame. The worker reports the cause once and gives up. |
| `Medium_ConnectingWorker.OneThatHadAMasterTriesAgainAfterAWrongAnswer` | A worker that was connected once meets bytes that are no frame, reports them, and connects to the master that follows. |
| `Medium_ConnectingWorker.OneWithoutAnAnswerTriesAgain`, `OneWithASilentMasterLeavesAtTheLimitAndTriesAgain` | A connection that ends without an answer and a master that stays silent past the limit are reported and tried again. |

## test_worker_agent/

The agent's logic runs small and its threads and devices run medium. The cache's promises are in
`tests/extension/dispatch_executor/test_worker_buffer_cache.cpp` and the executor's in
`test_dispatch_executor.cpp` there.

### test_worker_agent_step.cpp

`Small_WorkerAgentStep` runs a `WorkerAgent` with `own_threads` false on `Runtime::create_host()`, over
the worker endpoint of a `TestSupport::ExecutorFabric`, with the fabric's `ManualClock` as
`WorkerAgentOptions::clock`. The case sends the master's frames through the fabric, calls
`WorkerAgent::step()` for the link and one batch, and settles the fabric so the replies reach the
master end. `register_master` plays the master: it answers the newest `REGISTER` with a `WELCOME`.

| Test | What it proves |
| --- | --- |
| `Small_WorkerAgentStep.IdleHeartbeatCarriesTheNextTaskID` | After task 41 finished and nothing is held, the heartbeat that falls due carries `oldest_held_task_id` 42 and a queue depth of 0. |
| `Small_WorkerAgentStep.NewSessionClearsTheCache` | A reconnect to the same `session_id` keeps the cache and the ids seen, so a dispatch repeated there runs once. A reconnect to another session clears both, and `reconnects` counts both. |
| `Small_WorkerAgentStep.Regression_StopEndsTheLinkAtOnceWhenTheAgentOwnsNoThread` | `stop()` on an agent without threads closes the link without moving the clock, and the master sees the loss once the fabric settles. |
| `Small_WorkerAgentStart.Regression_ANameAbove255BytesIsRefusedBeforeConnecting` | A name `REGISTER` cannot carry fails `start()` with `InvalidArgument` naming the limit, and the transport was never started. |
| `Small_WorkerAgentStart.Regression_ALabelValueAbove255BytesIsRefusedBeforeConnecting` | A label value of 300 bytes fails `start()` naming the label and its length, and the transport was never started. |

### test_worker_agent.cpp

The `Medium_DispatchExecutorTest` cases drive one `WorkerAgent` with its threads through an
`InProcessTransport` and open no socket. `AgentRig` builds the agent on a runtime of its own over a
worker endpoint. `MasterSide` plays the other end: it owns the fabric and the master endpoint, whose
`RecordingTransportEvents` keep every frame the agent sends, and it sends the master's frames. The agent
connects when the first `connect()` starts the master endpoint. `register_master` answers `REGISTER` with
the `WELCOME` of `tests/support/worker_wire.hpp`. Every wait is on a condition, bounded at 30 s.

| Test | What it proves |
| --- | --- |
| `KernelSeesBufferSizes` | The kernel reads `size_bytes` of its input and its output views: 12 and 20. The input comes from a `BUFFER_REQUEST` the test answers with two chunks across the agent's threads, and the output leaves in chunks of 8 bytes. |
| `DispatchRunsOnTheDeviceItNames` | Two dispatches name devices 0 and 1, and the kernel records the device of the queue it is handed: both succeed, on two devices. Skipped on a worker with fewer than two devices. |
| `ADeviceOutsideTheFirstOnesContextReadsWhatItWrote` | One task fills a buffer on device 0 and a second copies it on a device of another SYCL context. The second succeeds with the first one's bytes and asks the master for nothing. Skipped when every device shares one context. |
| `Regression_NoThreadOfAWorkerTouchesDeviceMemoryOnTheHost` | The worker's runtime keeps Device memory on guarded pages. A pull of two chunks, a queue kernel and the reply leave the process alive, and the output equals the input. Skipped when SYCL has no CPU device. |
| `AKernelIsHandedTheMemoryOfItsKind` | A queue kernel's output view is device memory and a host kernel's is pinned host memory: `sycl::get_pointer_type()` reads each as it reads an allocation of that kind, since a CPU backend may read both as host memory. |
| `DispatchesOverDisjointBuffersAreInFlightTogether` | Two dispatches with disjoint outputs, on devices 0 and 1 when the worker has two and both on device 0 otherwise, have both kernels inside the rendezvous at once; with two devices they ran on two. |
| `DisconnectEndsAnOpenInputPull` | With no pull idle timeout a task asks for its input and the master's connection is lost before any chunk arrives. The task ends as `InputUnavailable`, its kernel never runs and the cache holds no byte of the abandoned pull. A task of the next connection runs on the same exec thread. |
| `APartSendsOnlyTheBytesOfItsRuns` | A part `[2, 5)` streams back exactly bytes 8 to 20 of its output, the last chunk flagged, with the tripled words at their offsets. |
| `Regression_APartThatUpdatesAnOperandNeverStartsFromAnEarlierPartsWords` | A part that adds one to its operand is sent twice under one version. Each time the worker pulls the operand from the master, and both replies hold the master's words plus one. |
| `APartOnAWorkerRunsTheRegisteredKernelOverItsRange` | Parts `[0, 3)` and `[3, 8)` dispatched with a part range run the registered part kernel over their own ranges; the words they stream back, stitched by range, equal the words of the part `[0, 8)` and the values computed in the test. |
| `APartOfAnUnregisteredOperationIsRefused` | A part of an operation with only a whole kernel reaches the master as `PartUnsupported`, so the master sends that worker no more parts, and no kernel runs. |
| `AWholeDispatchRunsTheWholeKernel` | A dispatch with no range runs the whole kernel and not the part kernel registered for the same operation. |

`deliver_as_one_batch` makes two dispatches share one run: the first asks for an input, the second
is delivered and accepted while that pull is open, and then the input's one chunk arrives.
`Rendezvous` lets a kernel enter, wait for a partner up to a bound, and leave, and keeps the most
kernels inside at once.

## test_worker_main.cpp

The exit-code tests of `Medium_WorkerMainTest` call `run_worker()` against a master
listening with `TCPTransport::make_master()` on a port the OS chooses, through `ServedWorker`, which
runs the worker on a thread of its own with an empty secret and reconnecting off. `FakeMaster` is a
`TransportEvents` on the master endpoint that answers `REGISTER` with a `WELCOME`, and in one of its two
scripts closes the connection behind it. Each wait for an exit code is bounded at 60 s.

| Test | What it proves |
| --- | --- |
| `UnreadableSecretFileExitsOne`, `ShortSecretFileExitsOne`, `UnknownLogLevelExitsOne`, `BadFlagExitsOne` | Exit code 1. Each test captures the error stream and finds the file name, `31 bytes` and `at least 32`, the five level names, or the parser's line. All four return before a runtime is built. |
| `AMissingSecretForAnotherMachinesMasterExitsOne`, `AMasterWithoutAPortExitsOne` | Exit code 1 for an option the transport refuses: no secret for a master at `192.0.2.1`, an address kept for documentation, and a master at port 0. |
| `VersionPrintsTheProtocolAndExitsZero` | `--version` prints `K_PROTOCOL_VERSION` as `protocol v<number>` and the build, and returns 0. |

### `SignalStopsWithExitZero`

Exit code 0. The fake master welcomes the worker and waits for its first `HEARTBEAT`, which a
worker sends only once it is registered. The test then raises `SIGINT`, the first signal a worker
process serves; `run_worker()` installed its handler and is still running, so the handler, not the
default, receives it. The worker returns 0 and the master receives `GOODBYE`.

| Test | What it proves |
| --- | --- |
| `AMasterWithAnotherSecretExitsThree`, `AMasterOfAnotherVersionExitsFour` | The worker meets a master that holds a secret, which the worker does not, or a listener that answers with a frame of another version. It returns 3 or 4 at the first answer. |
| `MasterNotReachedExitsTwo` | Exit code 2. Nobody listens on `127.0.0.1:1` and the worker's connect timeout is 1 s. |
| `Regression_AMasterThatLeavesInOrderExitsZero` | Exit code 0. The fake master sends `WELCOME` and `GOODBYE` and closes nothing; the worker closes the connection and ends, since reconnecting is off. |
| `MasterLostWithoutReconnectExitsFive` | Exit code 5. The fake master sends `WELCOME` and closes the connection; the worker runs with reconnecting off. |

## test_worker_options_parser.cpp

The parser tests pass an `EnvironmentReader` over a table, so no test changes the environment of
the test process. Every test runs small but `ProcessEnvironmentOverloadReadsTheFlags`, which reads the
real environment.

| Test | What it proves |
| --- | --- |
| `TheMasterAloneLeavesTheDefault`, `EveryFlagIsRead` | `--master` alone leaves each setting at the default of the flag table, one row per default. The second test gives every flag, half as `--flag value` and half as `--flag=value`, and reads each field back. |
| `EnvironmentFillsWhatNoFlagGives`, `FlagBeatsEnvironmentBeatsDefault`, `EmptyVariableCountsAsUnset` | With no flag, each of the eight variables sets its field. With `--max-jobs 3` and `SR_WORKER_MAX_JOBS` set to text that is not a number, the flag wins and the variable is never parsed. A variable set to nothing leaves the default. |
| `HelpNamesTheFlagOrVariable`, `VersionNeedsNoMaster` | `--help` and `--version` are answered without `--master`. The usage text names each of the thirteen flags and nine variables, one row each. |
| `LabelsComeFromTheVariableAndRepeatedFlags`, `TheVariableHoldsPairsSeparatedByCommas`, `NoLabelGivesAnEmptyList` | `SR_WORKER_LABELS` and two `--label` flags give three labels, the variable's first. The variable splits at each comma and a label's value may hold '='. An empty variable counts as unset. |
| `ALabelThatBreaksARuleIsRefused`, `ALabelAbove255BytesIsRefused` | An empty key, a label with no '=' and a repeated key are each refused, from a flag and from the variable, and so is a repeat across the two. A key or a value over 255 bytes is refused. Each message is one line that starts with `--label` or `SR_WORKER_LABELS`. |

### `EachRefusalNamesWhatWasWrong`, `NameAbove255BytesIsRefused`

Nineteen command lines the parser refuses: no master, a flag without its value, an endpoint
without a port, port 0, an unbracketed IPv6 address in `SR_MASTER`, an unknown flag, a stray word,
a value given to `--no-reconnect`, and a number that is zero where one is needed, too large,
negative, fractional, empty or not a number. Each message is one line, and a refused value's line
starts with the flag or the variable it came from.

## test_cluster.cpp

The file tests Cluster without a worker: attach, shared buffers, versions and the option checks.

| Test | What it proves |
| --- | --- |
| `AMasterWithNoWorkerReportsNone` | An attached master with no worker reports none and offloads nothing. |
| `ADetachedMasterReportsNoWorker` | A detached master reports no worker. |
| `ASharedBufferGetsAHandle` | A shared buffer gets a valid wire handle whose version bump_buffer() raises by one. |
| `AnUnsharedBufferHasNoHandle` | A buffer nobody shared has no wire handle. |
| `ALivenessTimeoutBelowTheMinimumIsRefused` | A liveness timeout under one millisecond is refused. |
| `ALivenessTimeoutOfTheMinimumIsAccepted` | A liveness timeout of exactly the minimum is accepted. |

## test_registered_task/test_registered_task.cpp

The file tests record_registered_task(): the recorded node runs the registered kernel on this
machine.

| Test | What it proves |
| --- | --- |
| `TheKernelRunsLocally` | A run with no cluster calls the registered kernel with the task's views. |
| `Medium_RegisteredHostKernel.Regression_TwoThatStayHereRunAtOnceWithTheSubmitFunnelOn` | With `submit_funnel` on and two worker threads, two host kernels are inside their bodies at the same time. |
| `Small_RegisteredHostKernel.Regression_ItRunsOnARuntimeWithoutADevice` | `Runtime::create_host()` runs a registered host kernel, which needs no queue. |
