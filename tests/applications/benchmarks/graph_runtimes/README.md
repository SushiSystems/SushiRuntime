# graph_runtimes tests

The tests of the graph runtime comparison under `applications/benchmarks/graph_runtimes/`. With
`SR_BUILD_BENCHMARKS` on, `CMakeLists.txt` builds them, with the harness, SushiRuntime's side and
the contenders' catalog, into `sr_graph_runtimes_tests`, labelled `graph_runtimes`. The runners
run their kernels on the CPU device, so no GPU is needed; the contenders' CUDA programs are not
built here.

| Folder | Tests |
| --- | --- |
| `harness/` | Options, workloads and oracles, statistics, the row plan, the result file and the driver |
| `sushiruntime/` | GraphSession, the chain recording, the catalog and every runner on the CPU device |
| `contenders/common/` | The rows a contender measures and the factories they use |
