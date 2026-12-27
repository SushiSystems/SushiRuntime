# Tests

`tests/` mirrors `modules/`. The tests of the header
`modules/<tier>/<module>/include/SushiRuntime/<module>/<name>.hpp` are in
`tests/<tier>/<module>/test_<name>.cpp`, and its benchmark is `benchmark_<name>.cpp` beside it. A
test that crosses modules belongs to the highest-tier module it uses, in the file of the unit whose
behaviour it checks. `sushicore.tools.testing.check_test_mirror` checks the mirror.

Each `tests/<tier>/<module>/` folder has a `CMakeLists.txt` that puts the module's tests into
`sr_<tier>_tests` and, under `SR_BUILD_BENCHMARKS`, builds `sr_<module>_benchmarks`, and a `README.md` that records what its tests
prove and why they are built the way they are. `tests/CMakeLists.txt` adds the folder of every
module that is switched on.

| Folder | Holds | Program |
| --- | --- | --- |
| `foundation/`, `platform/`, `engine/`, `surface/`, `extension/` | The tests of each module, one folder per module | `sr_<tier>_tests`, `sr_<module>_benchmarks` |
| `package/` | A consumer project that builds against an installed SushiRuntime | `Package.InstallsToAPrefix`, `Package.RunsAConsumerWithNothingButThePrefix` |

`tests/surface/api/test_sushiruntime.cpp` builds its own program, `sr_api_allocation_tests`: it
replaces the global `operator new`, and a replacement is program-wide.

The code the tests of several modules share is in internal modules that only the tests build:
`test_runner` holds the entry point of every program, `measurement`, `thread_barrier`,
`device_probe` and `usm_guard` sit in the foundation tier, and `probe_tasks` and
`runtime_assembly` in the engine tier. Their READMEs are in `modules/<tier>/<module>/`.

`tests/support/` holds the headers every test may include as `"support/<name>.hpp"`.
`tolerance.hpp` comes from the sushicore package, included as `"tolerance.hpp"`, and derives a
floating-point tolerance from a rounding bound, so no comparison spells one. `runtime_environment.hpp` registers one `testing::Environment`
per program that makes the runtime and the device queue on first use and releases them after the
last test, and `context_environment.hpp` does the same for the one device `RuntimeContext` an engine
test program shares; a medium test that needs either derives its fixture from `TestSupport::RuntimeTest` and
never builds its own. Both include `sycl_platform_environment.hpp`, whose environment loads the SYCL
adapters once before the first case of a program, outside a death test's child, so a small case that
reaches a device is not charged the 0.4 s the adapters take; the cost stays with the test programs, and
the shared `main` in `modules/foundation/test_runner` keeps no SYCL edge. A test that needs another configuration asks the environment for the runtime
of a `RuntimeShape` (forced onto the scheduler, a worker count, the rebalancer, the submit funnel, forced onto the chain), made once per
shape; `LayerRuntimeTest` runs a row on the default runtime (false) and on the one forced onto the
scheduler (true). `stepping_tick_source.hpp` is a SushiProfiler tick source that moves by one on every reading, so the zones of a
collector built over it nest the same on every run, and `buffer_contents.hpp` reads, fills and windows a buffer's contents,
`slot_buffers.hpp` makes one device, one shared and one host counter buffer, and
`adopted_handles.hpp` builds a `Buffer` or `State` over a made-up address with
`RecordingAllocationOwner`, `installed_offload.hpp` installs an offload coordinator on a runtime for one
scope, `accepting_offload_coordinator.hpp` takes every node it is offered and completes it from a thread it
owns, `kernel_math.hpp` holds the index math and arithmetic of the `NdRange` test kernels as host functions
of plain ids, so a small test calls them and the launch test passes them values out of `sycl::nd_item`, `worker_wire.hpp` holds the frames a test of a worker plays its master with,
`registered_worker.hpp` connects a peer to a `WorkerDirectory` and registers it, `fake_instance_memory.hpp` is
the heap adapter of the two ports a device's bytes go through: it gives a device's bytes an address the host
cannot read them at, bounds each memory space and fails the copies a test tells it to, `handle_table.hpp` mints
handles over a test's addresses, `shared_buffer_rig.hpp` holds a `SharedBuffers` over the last two,
and `executor_fabric.hpp` joins a master and a worker endpoint of an `InProcessFabric` on `ExecutorDrive`s that a test steps: the unit under test takes one endpoint and the test reads what it sent, and the peers it closed, in the events the other endpoint records, `background_run.hpp` runs a graph on its own thread so a run that never returns fails a test instead of hanging it, `eventually.hpp` waits a bounded time for a condition another thread makes true, `single_frame.hpp` yields one frame with any flag byte as a stream, `octet_text.hpp` views text and vectors as spans of octets and converts
octets from and to hexadecimal text, and `submitting_threads.hpp` collects the distinct threads a test's command groups and task bodies
were submitted from.

The tests of `transfer`, `device_profile`, `partitioning`, `partition_session` and `coherence` share four of them.
`fake_profile_probe.hpp` holds `FakeProfileProbe`, which answers every probe from fixed rates and a
speed per device, with the builders `host_key()` and `round_profile()`.
`fake_transfer_path.hpp` holds the doubles: `FakeTransferPath` connects every pair of spaces and
copies with `memcpy`, `ClosedTransferPath` connects none, and `FixedMemoryProbe` reports one
gigabyte free.

`transfer_path_doubles.hpp` holds the doubles of the path tests: `CPUSpaceQueues` answers one SYCL CPU
queue for every space, `FixedPeerAccess` grants or refuses every request and counts them, and
`RecordingTransferObserver` keeps each copy it hears.

`partition_problem_builder.hpp` holds the partitioner tests' builders: `speed_model()` makes a
`CostModel` of `round_profile()` devices, `add_devices()` gives each device a pool of its own and
the `"pcie"` path, `add_buffer()` adds a planned buffer, and `chain()` builds a chain whose node `i`
writes buffer `i` and reads buffer `i - 1`; `state_chain()` is that chain with node `i` also writing
buffer `i - 1`, so every buffer outlives the step and is live for all of it. `independent_nodes()`
builds nodes of 1000 operations with no edge, each writing a 100-byte buffer of its own.

One function, `sushiruntime_add_test_program` in `cmake/SushiRuntimeTests.cmake`, builds every
program, so each is linked, placed and registered the same way.

A test unit that instantiates a kernel, by recording one through the API or by calling
`parallel_for` or `single_task` itself, is listed in `DEVICE_SOURCES` beside its program's
sources. Only those units compile with `-fsycl` and the device targets; the others compile for
the host, and a kernel recorded in one of them stops the build on the assertion of
`api/detail/device_pass.hpp`. `tools/layering/check_device_sources.py` checks the lists.

## Sizes

A test's size is its CTest label, taken from the prefix of its GoogleTest suite name, never from
a folder. Every `sr_<tier>_tests` program and `sr_api_allocation_tests` registers the three
prefixes; `cmake/SushiRuntimeTests.cmake` sets the label and the time limit per case. A suite with no
size prefix would register no test, so `sushi_check_test_sizes()` of the sushicore package fails the
build of its program.

| Suite prefix | Label | The test may use | Time limit |
| --- | --- | --- | --- |
| `Small_` | `small` | The memory of its own process, one thread, an injected clock and seed; no device, file, socket, sleep or child process | 1 second |
| `Medium_` | `medium` | The device the program made once (`tests/support/runtime_environment.hpp`), threads, a death test's child process, localhost, a per-test temporary folder | 10 seconds |
| `Large_` | `large` | A real GPU; the test skips when none is present | 120 seconds |

An intermittent test is quarantined by naming it in `SR_QUARANTINED_TESTS` in
`cmake/SushiRuntimeQuarantinedTests.cmake`, with an entry in `docs/backlog/README.md`. A test that fails
on one SYCL toolchain alone is named in `SR_QUARANTINED_TESTS_<toolchain>` of the same file. Either keeps its size and gains the label `quarantined`, and it runs in a test of its
own, apart from the shards.

### Shards

A case run in a process of its own pays the process and runtime start-up, which is most of a
small case. `cmake/SushiRuntimeTests.cmake` registers the cases in shards instead: per module of a
tier program (per program for `sr_api_allocation_tests` and the examples) and per size, N CTest
tests named `<program>.<module>.<size>_shard_<i>of<N>`, each running the program with a
`--gtest_filter` over the module's suites, `GTEST_TOTAL_SHARDS=N` and `GTEST_SHARD_INDEX=i`.
GoogleTest splits the filtered cases between the shards, so every case runs in exactly one, and a
shard carries the size label and the module label, so `sr test --module` still selects it. N is the
case count of the size divided by the cases one shard holds, rounded up: `SR_SHARD_CASES_SMALL`
(300), `_MEDIUM` (25) and `_LARGE` (1). The count comes from the `TEST`, `TEST_F`, `TEST_P`,
`TYPED_TEST` and `TYPED_TEST_P` declarations and the typed instantiations in the module's sources,
so a parametrised suite counts once and N is a floor. A shard's timeout is the size's time limit
times the cases it holds, plus `SR_SHARD_STARTUP_SECONDS` (5) for the process to start.

The filter also selects the instantiated names, `<prefix>/<suite>.<case>/<index>` and
`<prefix>/<suite>/<index>.<case>`. A suite name is declared once per program, and a parametrised
case name has no `-`: GoogleTest aborts on both.

Each shard writes its cases to `test_results/gtest/<shard>.xml` in the build tree.
The budget reader of the sushicore package, which `sr test` runs, reads those files, so the
per-case limits apply to a case in a shard. `GTEST_SHUFFLE` and `GTEST_RANDOM_SEED` of the calling environment reach every
shard.

`sr test --label <label>` runs one label; `sr test` with no label runs the three sizes. Every run
but `--label quarantined` leaves the quarantined tests out. They run in the nightly workflow,
where they never gate. The two `Package.*` tests are plain CTest tests and carry the label
`package`.

The `sr_<module>_benchmarks` programs are not registered with CTest. `sr bench` runs them.

## What a test may reach

- A test reaches a module through its public headers. A promise only a private header or a
  surface module's internal name could show is a backlog entry, not a test.
- A port is tested through its in-memory adapter, which ships beside the port; no test writes a
  stand-in of a type the repository owns.
- A test's size follows what it touches: a bridge test that touches no device is small, and a
  death test is medium, since it starts a child process.
- A header whose promises are all compile-time has a `compile_<name>.cpp` beside its test path,
  which includes it alone and is never run.
- Trivial code, such as an empty default or a one-line comparison, has no test.

## Source comments

A source comment keeps one line. The `@see` line in a file's header gives the path of its module's
test README, and a `//` line that ends in `see README.md` refers to that same file.

The test names in the READMEs are the second argument of the `TEST` macro, so a heading can be
found in its source file by a plain search.
