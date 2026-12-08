# buffer_exchange

The module moves buffer bytes between a master and its workers: `SharedBuffers`, which gives each shared
buffer a version and copies its bytes, and the exchange that serves pulls in chunks and
applies the chunks of a task's outputs. It is an internal module: its headers reach the modules that
name it and the tests, and are never installed. It is built with the distributed layer, under
`SR_ENABLE_DISTRIBUTED`, and every name it declares is in `SushiRuntime::Distributed`.

A buffer is a `GlobalHandle`, and the wire carries the handle itself.
`SharedBuffers` keeps no address: a copy asks the `HandleResolver` where the instance is.

It depends on `core`, `handle`, `machine`, `task`, `transport` and `wire`. From `machine` it uses
`ByteRuns` alone (`machine/byte_runs.hpp`), the runs a part writes.

Each task's output chunks land through one `OutputLanding` (`output_landing.hpp`).
`BufferExchange::declare_landing()` registers one for a task before it is sent; a task with none lands
through `WholeOutputLanding` in `source/`. `apply_output_chunk()`, `finish_task()` and
`forget_task()` go to the task's landing and do not branch on its kind, and `serve_pull()` asks the
registered landings which device holds an input. A third way of landing is one more `OutputLanding`;
nothing in the exchange changes.

A task that runs one part of a split node registers a `PartOutputLanding` (`part_output_landing.hpp`)
before it is sent: the device whose instance it reads and writes, its inputs, and the `ByteRuns` of each
output. Its output chunks then go through the part's own table, `PartTransferTable` in `source/`:
each chunk must be the next bytes of a declared run, in run order. A chunk outside the runs is
`Malformed` and writes nothing; one inside them but out of order is `Gap` and starts the output over.
The output is whole when every run arrived, and bytes outside the runs are never written. A pull of
a part's input is served from the declared device's instance. `SharedBuffers::read()` and `write()`
take that device; with none they use the lowest device that holds an instance, as before.

## Public entry points

| Header | Holds |
| --- | --- |
| `shared_buffers.hpp` | `SharedBuffers`, `BufferAccessStatus` |
| `buffer_exchange.hpp` | `BufferExchange`, `BufferExchangeStatistics`, `ChunkStatus` |
| `output_landing.hpp` | `OutputLanding`, `LandingContext`, `refused_write()` |
| `part_output_landing.hpp` | `PartOutputLanding` |
