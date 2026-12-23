# benchmarks

Scenario benchmarks: each folder measures a whole subsystem with its own `main()`, and
`sr bench <name> -- <options>` runs it from the Release tree. A benchmark
prints numbers and writes a result file; it passes or fails no test run. The test tree's micro
benchmarks (`sr_<module>_benchmarks`) are run by `sr bench` with no name.

| Folder | Measures | Run |
| --- | --- | --- |
| `cluster_transfer` | The round trip of a task between a master and a worker on another machine, by buffer size | `sr bench cluster_transfer --distributed -- <options>` |
| `graph_runtimes` | Five GPU task-graph workloads on SushiRuntime's three execution layers, beside raw CUDA, Taskflow and Kokkos | `sr bench graph_runtimes [--contenders] -- <options>` |
