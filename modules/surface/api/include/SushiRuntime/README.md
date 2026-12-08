# SushiRuntime public headers

This folder holds the umbrella header and the `api/` folder.

| Entry | What it holds |
| --- | --- |
| `sushiruntime.hpp` | The umbrella. It includes 46 headers: the fluent API (the 19 of `api/fluent.hpp` and 11 more), and 16 of `core/`. `api/fluent.hpp` is an umbrella too; no module includes either. `modules/surface/api/README.md` lists them. |
| `api/` | The fluent v1 API, one folder per concern. |

The sub-folders of `api/`, each with its own page:

| Folder | Page |
| --- | --- |
| `data/` | [data/README.md](api/data/README.md) |
| `detail/` | [detail/README.md](api/detail/README.md) |
| `graph/` | [graph/README.md](api/graph/README.md) |
| `interop/` | [interop/README.md](api/interop/README.md) |
| `launch/` | [launch/README.md](api/launch/README.md) |
| `runtime/` | [runtime/README.md](api/runtime/README.md) |
| `vocabulary/` | [vocabulary/README.md](api/vocabulary/README.md) |

The core headers are documented in
[modules/foundation/core/README.md](../../../../foundation/core/README.md), each under its own name;
`version.hpp` declares the version macros, `runtime_version()` and the version check.
