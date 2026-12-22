# Build command line

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-153 | P2 | open | Carry the Windows ROCm route to a consumer of the runtime package | A consumer built against a --rocm runtime package finds the ROCm paths and links with lld, and the route becomes the default when present |  | `cmake/gpu/Rocm.cmake` |  | 2026-11-15 |
| B-162 | P2 | open | Fail sr test when its filter selects no case, and describe --filter as a case filter | sr test --filter with no match exits non-zero, and the --filter help and example name GoogleTest case patterns |  | `cli/sushiruntime/cli.py` |  | 2026-11-17 |
| B-186 | P2 | blocked | Configuring leaves empty `CXX-DetectStdlib-*.h` files in the root | B-56 is closed and the symptom is gone | B-56 |  |  | 2026-10-19 |
| B-252 | P2 | open | A program using the Windows package alone does not see an NVIDIA GPU | The Windows package holds every library its ur_adapter_*.dll files import from the toolchain. |  |  |  | 2026-12-17 |
| B-253 | P3 | open | Take four kernel-free units off the device lists and drop SushiCore's private call | The three graph_runtimes runners and test_batch_run_handle.cpp compile for the host; no _sushi_sycl_ call is left. |  | `cmake/SushiRuntimeSyclTarget.cmake` |  | 2026-12-22 |
