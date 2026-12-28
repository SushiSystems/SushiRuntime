# api

The fluent v1 API: data handles, launch geometry, the data-flow vocabulary, the graph builders and
the Runtime entry point.

| Folder | Page |
| --- | --- |
| `data/` | [data/README.md](include/SushiRuntime/api/data/README.md) |
| `detail/` | [detail/README.md](include/SushiRuntime/api/detail/README.md) |
| `graph/` | [graph/README.md](include/SushiRuntime/api/graph/README.md) |
| `interop/` | [interop/README.md](include/SushiRuntime/api/interop/README.md) |
| `launch/` | [launch/README.md](include/SushiRuntime/api/launch/README.md) |
| `runtime/` | [runtime/README.md](include/SushiRuntime/api/runtime/README.md) |
| `vocabulary/` | [vocabulary/README.md](include/SushiRuntime/api/vocabulary/README.md) |

`source/` holds the part of the layer that names an engine type; the section "The compiled
boundary" says what crosses into it.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

The module depends on `core`, `handle`, `report`, `log`, `region`, `machine`, `placement`,
`interop` and `context`, the other public modules, through its headers. Its sources depend on
`sycl`, `memory`, `device`, `observability`, `task`, `graph`, `execution`, `memory_exchange`,
`context_access`, `transfer`, `device_profile`, `partitioning`, `coherence`, `partition_session`,
`profile`, and the internal modules `engine_handles`, `region_boundary` and `topology`, whose `host_identity.hpp` names the
machine.

## The compiled boundary

The headers under `include/` hold the templates a caller's kernel instantiates. Whatever names a
type of the engine is compiled into the library, from `source/`.

| Source | Holds |
| --- | --- |
| `runtime.cpp` | `Runtime`: building the context, the rebalancer switch, the wait and `add_run_observer()` |
| `advanced_controls.cpp` | `AdvancedControls`: every answer it reads from the context |
| `buffer.cpp` | The allocation of a `Buffer` and its window copies |
| `interop.cpp` | `Interop`: the capabilities, the host export and the device import |
| `recorder.cpp` | `Recorder::record()`, scratch, the fault records and the check of a Dynamic's device slots |
| `node_emitters.cpp` | One function per `NodeKind` that adds a described node to the engine's graph |
| `late_window.cpp` | The per-step controls of a late-bound node: creation, update and read |
| `plan_cache.cpp` | `PlanCache`: the build and the compiled plan of one recorder |
| `region_composer.cpp` | `RegionComposer`: the sub-graph of each region and the stitched plan |
| `step_run.cpp` | A run's bookkeeping: the report, its counters, the hand-over of its observation, an asynchronous step and a batch |
| `layer_choice.cpp` | `choose_run_layer()`: the graph's run placement policy, then the scheduler, chain and replay rules; `choose_batch_layers()`: the same for a batch |
| `layer_steps.cpp` | `run_layer_steps()`: the scheduler's step loop and the one every in-order layer shares |
| `replay_submitter.cpp` | `ReplaySubmitter`: how many steps one launch of a recording runs |
| `batch_steps.cpp` | `prepare_batch_step()`, which readies each step of a batch entry, and `clear_batch_counts()` |
| `scheduled_batch_run.cpp` | `ScheduledBatchRun`: a batch as one sequence of the engine |
| `in_order_batch_run.cpp` | `InOrderBatchRun`: a batch submitted from the calling thread to one in-order queue |
| `host_access_guard.cpp` | `report_access_during_run()`, which a debug build calls on every host access of a `Buffer` or a `State` |
| `graph_id.cpp` | The process-wide counter `GraphId` draws from |
| `dispatch_device.cpp` | `dispatch_device()`, which a raw command group calls to plan its launch for its device |
| `dispatch_events.cpp` | `note_dispatch_event()`, which a task body calls for each event it submitted |
| `assertion_logging.cpp` | The assertion handler `Runtime::create()` installs, which logs a failed check at `FATAL` |

A recording verb is a template. It wraps the caller's kernel once in the `std::function` the
engine runs and fills a `Detail::NodeDescription` (detail/README.md); `Recorder::record()` stores
it, and each plan build hands it to the function of its kind. The engine runs a node's work
through that same `std::function` type, so the boundary adds no call to a step. The per-element
path is a template inside the SYCL command group and is compiled into the caller.

A data handle caches its address and its size, so element access touches the handle alone.
Buffer, State, Runtime, AdvancedControls and Interop hold a `ContextHandle`
(`modules/surface/context/README.md`) and name no type of the engine. The sources go from a
handle to the context through `Internal::ContextAccess` of the `context_access` module.

A run entry is a template too, over the graph and over the stop test. It hands the library a
`Detail::StepTarget` and a `Detail::StepPredicate`; `step_run.cpp` keeps the run's books and the
loops run in `layer_steps.cpp`, which [source/step_layers.md](source/step_layers.md) describes with
the layer choice and the two ways a batch runs.

## fluent.hpp

### Folder layout

fluent.hpp lists the headers of the fluent v1 API, the surface most users program against, and
declares nothing of its own. It is an umbrella (see "sushiruntime.hpp" below), so no header or test
of this repository includes it. The fluent layer is split by concern into folders of the same
shape.

| Folder | Holds |
| --- | --- |
| `data/` | The data handles (Buffer, State), Residency and DeviceIndex |
| `launch/` | The iteration geometry (Extent, NdRange) |
| `vocabulary/` | The data-flow DSL (Reads/Writes, In/Out/InOut, Coupled, On, Dynamic) and LateCount |
| `graph/` | The chainable builders (Graph, Region, DynamicGraph), the Recorder they record onto, and RunHandle, the receipt for a step started asynchronously |
| `interop/` | The Buffer-typed side of memory pairing with another API: the Interop facade and HostExport |
| `runtime/` | The Runtime entry point, RuntimeConfig, AdvancedControls, and the two headers that include the error and logging names |
| `detail/` | Callable traits, the replay callable of each node shape, the per-step StepMachinery, report building |

### Adding a node kind from a domain library

The runtime records and orders work and computes nothing of its own. A library above it adds
a node kind as a free function over the Recorder, which Graph::recorder() and Region::recorder()
return. `rule()` groups the nodes of one call under one registration index. `kernel(...)` records
a launch from a count, an Extent, an NdRange, a Dynamic or a DeviceSized, ordered by the Access it
is given. `scratch(...)` hands out USM the recorder frees with itself. `resolve(...)` turns
LateCounts into live words on the device, and a DeviceSized launch reads its width from such a
word. `graph/README.md` gives the contract of each.

```cpp
void record_scaled_copy(Recorder& recorder, const Buffer<float>& in,
                        const Buffer<float>& out, std::size_t count, float factor)
{
    float* stage = recorder.scratch<float>(count, in.device_index().value(), in.residency()).value();
    const BufferRegion staged = recorder.borrowed_region(stage, count * sizeof(float)).value();
    const float* source = in.data();
    float* target = out.data();

    auto rule = recorder.rule();
    recorder.kernel(count, Access(Reads(in), Writes(staged)),
                    [source, stage, factor](std::size_t i) { stage[i] = source[i] * factor; });
    recorder.kernel(count, Access(Reads(staged), Writes(out)),
                    [stage, target](std::size_t i) { target[i] = stage[i]; });
}
```

A caller passes `graph.recorder()` as the first argument, and the same function takes
`world.region(key).recorder()`.

### One namespace

Every public name is declared in `SushiRuntime`, once, by the header that defines it. No header
holds a `using` declaration or an alias for another namespace. A program that includes
`SushiRuntime/sushiruntime.hpp` writes `SushiRuntime::Runtime`, `SushiRuntime::Buffer<T>`,
`SushiRuntime::Reads` and `SushiRuntime::RunReport`.

`runtime/errors.hpp` declares nothing and includes what a run returns: `core/error.hpp` and
`core/result.hpp`, for `Error`, `ErrorCode` and `Result`. The surface carries no logging header. A
program that sets a level or a sink includes SushiLog's own headers, and
`log/sushiruntime_log_project.hpp` of the `log` module for `K_SUSHIRUNTIME_LOG_PROJECT`.

`OperationID` is declared in `SushiRuntime` and the `_op` literal in `SushiRuntime::Literals`, an
inline namespace, by `core/operation_id.hpp` of the core module. `RunReport` is declared by
`report/run_report.hpp` of the report module, and `BufferRegion` by `region/buffer_region.hpp`.

The free functions `when`, `sized`, `sized_from_device`, `based_at` and `based_at_device` of
`vocabulary/dynamic.hpp` are declared in `SushiRuntime` like every other name, so
`using namespace SushiRuntime` brings `when` into scope.

The engine's names are in `SushiRuntime::Internal::<Module>` and its headers are not installed.
The public class is `Graph`; the engine's graph module is `SushiRuntime::Internal::Graph`.

### Detail

`SushiRuntime::Detail` holds what the installed headers need and a consumer does not write: the
node descriptions, the step target, the callable traits and the checks behind a static_assert.
Its headers are installed because the templates of the surface name them.

The classes a graph is built from are in `Detail` too: `BuilderSurface`, `StepDriver`,
`PlanCache`, `RegionComposer` and `RegionChangeLog`, whose headers sit under `api/graph/` beside
the classes that use them. A consumer calls their members through `Graph`, `DynamicGraph` and
`Region`, and writes the key of a region as `DynamicGraph::RegionKey`.

No installed header names a type of the engine. `Detail::Plan`, `Detail::LateControls` and
`Detail::Context` stand for the compiled plan, the per-step controls of a late-bound node and
the context of a runtime: each is declared, never defined, and held by pointer. The first two
are declared here and `Detail::Context` by the `context` module.

A `Detail` type that crosses the compiled boundary is part of the binary interface: the library
and the consumer both read `NodeDescription`, `NodeStamp`, `StepTarget`, `AsyncRunState`,
`MemoryBlock` and `LateWindow` by their layout. The layout of a `Detail` type changes only with
the minor version, as a public type's does, and `version_matches()` is what tells a consumer that
its headers and the loaded library agree.

## sushiruntime.hpp

`SushiRuntime/sushiruntime.hpp` includes 53 headers: the 19 that `api/fluent.hpp` lists, 16 more
of the `api` module and 18 of `core`. The 16 are `api/data/device_index.hpp` and `residency.hpp`; `api/graph/access.hpp`,
`batch_run_handle.hpp`, `bound_operands.hpp`, `device_sized.hpp`, `dispatch_device.hpp`, `dispatch_events.hpp`,
`node_options.hpp`, `plan_view.hpp` and `run_batch.hpp`; `api/interop/host_export.hpp` and `interop.hpp`; and
`api/runtime/host_runtime_config.hpp`, `placement_scope.hpp` and `sycl_toolchain.hpp`. The 18 are the eight headers of the
core vocabulary (`assert`, `error`, `operation_id`, `ref_counted`, `result`, `span`, `sushi_ptr`,
`version`), what a node or its kernel states (`capture_fingerprint`, `determinism`, `node_cost`,
`operation_kind`, `placement_class`) and what a host gives a runtime (`clock`, `executor`,
`seeded_executor`, `thread_pool_executor`, `work_sharing`).
It includes no header of the engine; those are not installed.

`SushiRuntime/sushiruntime_testing.hpp` is the second umbrella, for a consumer's tests. It includes the
stand-ins a test uses in place of a real part, today `core/recording_allocation_owner.hpp`, and no header
of `sushiruntime.hpp`. Its compile test is `tests/surface/api/compile_sushiruntime_testing.cpp`.

### The umbrella rule

`sushiruntime.hpp`, `sushiruntime_testing.hpp` and `api/fluent.hpp` are the umbrellas, and `python -m sushicore.tools.layering.check_umbrella .`
enforces four rules, set by `K_UMBRELLA_*` in `tools/settings.py`.

- Only a program that consumes the library includes an umbrella: `applications/examples/`,
  `tests/package/` and the compile tests `tests/surface/api/compile_sushiruntime.cpp` and
  `compile_sushiruntime_testing.cpp`. No module
  header, module source or other test does; each includes the header that declares the names it
  uses.
- An umbrella holds includes and nothing else.
- An umbrella includes no other umbrella, which is why `sushiruntime.hpp` lists the fluent headers
  itself.
- Every public header of the `api` and `core` modules is in an umbrella unless
  `K_UMBRELLA_EXCLUDED` lists it. Excluded are the headers that only serve the implementation of
  another: `api/detail/`, the `*_storage.hpp` classes, `api/graph/plumbing/`, the request checks,
  the api log category, and the allocation, translation, bit, size, callable, export and id headers of
  `core`. The other modules (report, handle, machine, placement, region and the rest) are not
  consumer surface as modules and stay outside the check; their headers reach a consumer only
  through the headers above.

## Designs

<!-- designs:begin -->
- [LAYERED_EXECUTION](../../../docs/design/LAYERED_EXECUTION/README.md): What SushiRuntime adds so that SushiBLAS, SushiAI and SushiEngine can say where their work runs without writing it into their code: a placement vocabulary on every node, a description of...
<!-- designs:end -->
