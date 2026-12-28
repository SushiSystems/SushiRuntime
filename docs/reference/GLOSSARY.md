# Glossary

The words this repository's documents use. A term defined in code names the header that holds it.

## The runtime

| Word | Meaning |
| --- | --- |
| Fluent API | The public surface under `modules/surface/api/include/SushiRuntime/api/`: `Runtime`, `Buffer`, `State`, `Graph`, `DynamicGraph`. A consumer includes it through `<SushiRuntime/sushiruntime.hpp>` |
| Public module | A module whose headers are installed and whose names are in `SushiRuntime`: `core`, `handle`, `log`, `machine`, `placement`, `region`, `report`, `interop`, `context` and `api`; `profiling` when the library is built with `SR_ENABLE_PROFILER`; and `transport`, `in_process_transport`, `worker_types`, `cluster_load` and `distributed` when it is built with `SR_ENABLE_DISTRIBUTED` |
| Internal module | A module marked `INTERNAL`: its headers are not installed and its names are in `SushiRuntime::Internal::<Module>` |
| Rule | What one recording verb adds to a graph: one node, or the nodes an extension records together |
| Refusal | The `Error` a recorder keeps when it refuses a recording; `refusal()` reads it and the next run returns it |
| Work sharing | Running one node in parts on several devices; `Runtime::set_work_sharing` turns it on, sizing the parts by time or by energy |
| Split | What a node states so it can run in parts: `NodeSplit`, with a range map per operand, an operation, parameter words, a grain, a cost and a join |
| Part | One sub-range `[first, last)` of a split node's extent, run on one executor by its `PartRunner` |
| Grain | The step a split's parts are cut on; every part's range is a multiple of it |
| Fold node | The node a `Fold` split adds after its parts, on the join device, which combines their partials |
| Join device | The device whose instance holds a split node's output; the fold or the join runs there |
| Landing | Where a part's output lands: `BufferExchange` writes the byte runs of a remote part into the join device's instance |
| Task | One unit of work in a graph. It declares the memory it reads and writes; the runtime derives the order |
| Node | A task as the engine's graph stores it, with its successors and in-degree (`task/node.hpp`, internal) |
| Hazard | A pair of accesses to the same memory that fixes an order between two tasks: read-after-write (RAW), write-after-read (WAR) or write-after-write (WAW) |
| Plan | A compiled graph. It is built once and replayed every step; its topology is fixed |
| Sentinel | The completion node the engine links every leaf of a plan to. A scheduled run ends when it fires |
| Late-bound value | A size, base or enable flag a plan leaves open and resolves at each run, on the host or from a value a kernel wrote on the device |
| Residency | Where a `Buffer`'s memory lives: `Shared` (host-addressable USM, the default), `Device` (device USM, host access through `read_range` and `write_range`) or `Host` (pinned host USM, readable while kernels run) |
| USM | SYCL unified shared memory: allocations addressed by plain pointers |
| Residency directory | `ResidencyDirectory` of the internal `memory` module: one entry per handle, holding each instance's address, memory space and kind of USM. The allocator keeps no table of its own |
| EBR | Epoch-based reclamation: freeing memory other threads may still read, without locks (`memory/epoch_reclamation.hpp`, internal) |
| Region | One partition of a `DynamicGraph`, keyed by a `RegionKey`. It compiles on its own and is added or dropped between steps |
| Chain | The in-order path that runs a chainable plan from the calling thread, without the scheduler |
| Layer | Which path ran a step, reported in `RunReport::layer` (`ExecutionLayer`) |
| Registration index | The number a task takes when it is added; the nodes of one `Recorder::rule()` scope share it. `NodeEventRecord::node_index` is numbered by it |
| Node event record | `NodeEventRecord`: the submit, start and end times of one dispatch, with its device and submitting thread, collected while the runtime has an observer |
| Clock pairing | `ClockPairing`: an event-clock reading of a device and its steady-clock time, at the middle of the offset bounds the run's dispatches give, with half their width as its uncertainty; one per device (`DeviceClock`), since two devices may not share an event clock |
| Replay lane | A run of a replayed plan's nodes recorded one after another, so their order needs no edge; edges are recorded only between lanes. `RuntimeConfig::replay_lanes` chooses how a plan is spread over lanes |
| Idle kernel | A kernel that does nothing, recorded before a replayed plan's roots or after its sinks so that a launch has one root or one sink to pay for |
| Lane race | The first steps of a replayed plan, run on each candidate recording in turn and timed, after which the fastest is kept (`docs/design/GRAPH_REPLAY/LANE_RACE.md`) |
| Run observer | `RunObserver`: what `Runtime::add_run_observer()` adds; it receives a `RunObservation` for every finished run. While one is added, every run is timed; no plan is rebuilt when it is added or removed |
| Node table | `NodeTable`: one row per registration index of a plan, with the node's name, operation, optional cost and host-native flag; the plan builds it once |
| Graph id, graph label | `Graph::id()` is a process-wide identity, 0 after a move; `Graph::set_label()` names the graph for a profile. A plan copies both into its node table and a `RunObservation` carries the id |
| Node origin | `NodeOptions::origin`: the caller's own operation a node belongs to, written as the span attribute `origin` |
| Node cost | `NodeCost`: the operations, bytes read, bytes written, operation kind and element type a caller states one dispatch of a node does, in `NodeOptions::cost` |
| Device source | The SushiProfiler source `sushiruntime.device`, which reports the runtime's dispatches as spans (`profiling` module) |
| Zone | A timed scope the runtime writes into a SushiProfiler record, in the group `Runtime`; the names are in `docs/reference/PROFILER_KEYS.md` |
| Profiling queue | A second queue per device, built on first use with profiling enabled, that a graph dispatches through while the runtime has an observer |
| Offload | Sending one task to a remote worker through the optional distributed layer |
| `OperationID` | A 32-bit FNV-1a hash of an operation's name, written with the `_op` literal. It is what crosses the wire in place of code (`core/operation_id.hpp`) |
| Master, worker | The two roles of the distributed layer. The master owns the graph and the buffers; a worker runs the ops it registered |
| Cluster | One master and the workers registered with it. `Distributed::Cluster` is the handle `Cluster::attach` returns (`distributed/cluster.hpp`) |
| Kernel (distributed) | The function a worker runs for an `OperationID`. It receives the task's buffers as `BufferView`s and returns a SYCL event (`distributed/kernel_registry.hpp`) |
| Kernel registry | `Distributed::KernelRegistry`, the map from `OperationID` to kernel that is compiled into a worker's program |
| Local fallback | The kernel given to the verb that recorded a node; it runs on the master when the node is not offloaded or is taken back |
| Shared buffer | A USM allocation the master has made known to its workers, through `Cluster::share()`. Only a task whose buffers are all shared can be offloaded |
| Buffer handle | `Distributed::BufferHandle`: the id, version and size that name a shared buffer on the wire (`transport/buffer_handle.hpp`) |
| Buffer version | A number the master raises on every write to a shared buffer. A worker's cached copy at an older version is pulled again |
| Pull | A worker asking the master for the bytes of one buffer version it does not hold |
| Chunk | One frame's worth of a buffer's bytes, 256 KiB by default. A buffer crosses as a run of chunks |
| Frame | One protocol message on the wire: a 12-byte header and a payload of at most 1 MiB |
| Transport | What carries frames between a master and its workers: `Distributed::Transport`, implemented over TCP and over an in-process fabric (`transport/transport.hpp`) |
| Fabric | `Distributed::InProcessFabric`, which joins a master and workers inside one process for tests |
| Peer | One connection of a transport, named by a `PeerID` that is never reused. A worker that reconnects is a new peer |
| Shared secret | The key file a master and its workers hold in common, at least 32 bytes (`distributed/shared_secret.hpp`) |
| Handshake | The three frames (`HELLO`, `CHALLENGE`, `PROOF`) by which a master and a worker prove the shared secret to each other and make the keys of their connection |
| Sealed frame | A frame whose payload is encrypted and whose tag covers its header, its payload and its place in the connection (`link_security/frame_encoder.hpp`) |
| Registration | The two frames after the handshake: `REGISTER`, in which a worker says what it is and which kernels it has, and the master's answer `WELCOME` |
| Session | One master process as its workers know it. A worker that registers with a new session empties its buffer cache |
| Offload policy | `Distributed::OffloadPolicy`, which picks the worker of each offloadable task, or none (`cluster_load/offload_policy.hpp`) |
| Liveness timeout | The silence after which the master closes a worker, and a worker its master; 5 s by default |
| Task deadline | The longest a kernel may run on a worker before the master takes the task back; 30 s by default, 0 for no bound |
| Heartbeat | The frame a worker sends every second with its queue depth, its cache size and the oldest task it still holds |
| Reap | The master taking back one task whose worker is still registered: past its deadline, never confirmed, or absent from the worker's heartbeats |
| Redispatch | A task taken back from a worker and resubmitted to the scheduler, counted in `ClusterStatistics::redispatched` |
| Stale writeback | An output chunk the master refuses because its task is not out on a worker or it names another version than that task writes |
| Co-tenancy | The runtime sharing a machine with an engine's own threads: `RuntimeConfig` fixes its worker count, first core and pinning |
| Interop | `Interop`, which `Runtime::interop()` returns: exporting host memory and importing device memory another API allocated |

## Build and tools

| Word | Meaning |
| --- | --- |
| `sr` | This repository's command line, the package under `cli/`. It configures, builds, tests, runs and packages |
| `hub` | SushiStack's command line, which provisions several checkouts at once |
| sushicore | The Python package the `sr` CLI takes its shared commands and help page from |
| Toolchain | One of the four SYCL compilers `sr toolchain` or `SUSHI_SYCL_TOOLCHAIN` selects: intel-llvm, AdaptiveCpp, Intel oneAPI or SushiSYCL |
| Size | The label a test carries for what it needs to run: `small`, `medium` or `large`; `sr test --label` runs one, and `tests/README.md` gives each one's limits |
| Package suite | The suite that installs the runtime to a prefix, then builds and runs `tests/package/` with only that prefix on the path |
| Lane | One build configuration that is tested as a unit, such as the ASan build or the CPU-only build |
| Checker | A script under `tools/` that reads the repository and reports where it breaks a rule; it never rewrites a file |

## Planning codes

| Word | Meaning |
| --- | --- |
| `<TOPIC> phase <n>` | Phase `n` of `docs/design/<TOPIC>/README.md`; the ids are 1, 2, 3 in the order of its phase table |
| BB-, WP-, R, P, H codes | Retired phase codes, still read in past changelog entries and work folders: BB-n is ENGINE_BACKBONE_REFACTOR phase n+1, WP-n SIMULATION_ENGINE_SUBSTRATE_PLAN phase n+1 (WP-DOCS phase 9), R1 to R15 LAYERED_EXECUTION phases 1 to 15 and R16 phase 25, the physics requests R1 to R9 LAYERED_EXECUTION phases 16 to 24, P0 to P7 GRAPH_REPLAY phases 1 to 8, P1 to P4 of PROFILING its phases 1 to 4, and H0 to H10 GLOBAL_HANDLE phases 1 to 11 |
| G1 | The gate that added node event records; its design is in the version history |
| L1 to L17 | The owner decisions locked in §0.1 of the simulation substrate plan |
| Work folder | `docs/agent/<YYYY_MM_DD>_<WORK_NAME>/`, the files of a piece of work opened before the folder closed to new work |

## Design topics

A topic is a module or a subject that spans modules, and it has one design document.
The list is generated in `docs/design/README.md`.

**GLOBAL_HANDLE**: One identity for every buffer on every device and machine, resolved by the runtime, with the copies between devices planned as graph nodes. See [the design](../design/GLOBAL_HANDLE/README.md).

**LAYERED_EXECUTION**: What SushiRuntime adds so that SushiBLAS, SushiAI and SushiEngine can say where their work runs without writing it into their code: a placement vocabulary on every node, a description of... See [the design](../design/LAYERED_EXECUTION/README.md).

**PLAN_BUILD_COST**: What recording and compiling a task graph costs per node and per build, and how it is kept low: a tracker and a task graph that are used again, a cycle check sized to the graph, and recording entries taken from blocks. See [the design](../design/PLAN_BUILD_COST/README.md).

**BUILD_THROUGHPUT**: SushiBuild policy adoption, opt-in header checks, bounded SYCL linking, compute-GPU targeting, shared PCH and test kernel consolidation. See [the design](../design/BUILD_THROUGHPUT/README.md).
