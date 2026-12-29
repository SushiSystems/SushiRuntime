# SushiRuntime

SushiRuntime is a C++17 library for programs that run a graph of tasks on the CPUs and GPUs of
one machine through SYCL, ordering the work from the buffers each task reads and writes.

```cpp
        auto rt = Runtime::create().value();          // discovers hardware, starts the workers

        // The runtime keeps two buffers and swaps them; a rule reads one, writes the other.
        auto heat = rt.state<float>(N).value();
        for (std::size_t i = 0; i < N; ++i)
            heat[i] = (i == N / 2) ? 1.0f : 0.0f;   // a single hot cell in the middle

        auto sim = rt.graph();

        // The kernel receives the index and both buffers; the runtime tracks the access.
        sim.add_rule(heat, [](std::size_t i, const float* cur, float* next)
        {
            const float left  = (i == 0)     ? cur[i] : cur[i - 1];
            const float right = (i == N - 1) ? cur[i] : cur[i + 1];
            next[i] = cur[i] + 0.25f * (left - 2.0f * cur[i] + right);
        });

        // The graph compiles once and replays STEPS times.
        const auto report = sim.run(STEPS).value();
```

Source: `applications/examples/quickstart.cpp`

## Build

Standalone, with Git, Python 3.11 and CMake:

```bash
git clone https://github.com/SushiSystems/SushiRuntime.git
cd SushiRuntime
pip install -e ./cli
sr setup                          # hwloc, a SYCL toolchain, SushiLog and SushiProfiler
sr build
sr test
```

With SushiHub: `hub add sushiruntime` and `hub install-cli sushiruntime`, or
`hub link sushiruntime <path>` for a checkout you already have.
[`docs/getting_started/INSTALL.md`](docs/getting_started/INSTALL.md) has the prerequisites for
both.

Every build and test in this repository goes through `sr`.
[The CLI guide](docs/guides/CLI_GUIDE.md) lists the requirements and every command, and
[the integration guide](docs/guides/INTEGRATION.md) shows how another project links the
installed package.

## Status

SushiRuntime is at 0.12.0, below 1.0.0, so a MINOR release may break its public interface. The
graph, the scheduler, the memory tiers and the hardware discovery work on the three SYCL
toolchains its releases are tested on; a fourth, SushiSYCL, can be chosen with `sr toolchain sushisycl`. Offload to other machines is optional (`sr build --distributed`) and has the
limits that [the backlog](docs/backlog/README.md) lists. What is left is in
[the backlog](docs/backlog/README.md) as well.

## Performance

Medians of five processes a row on an NVIDIA GeForce RTX 3080 Ti under Windows 10 (driver CUDA
13.5, Release builds); lower is better. The SushiRuntime column names the layer that ran.
[docs/reference/BENCHMARKS.md](docs/reference/BENCHMARKS.md) has every row with its spread, and the
commands that rerun them.

| Workload | SushiRuntime | Raw CUDA Graph | Taskflow 4.1.0 | Kokkos Graph 5.3.99 |
| --- | ---: | ---: | ---: | ---: |
| One-node step, 100 steps in one run (us per step) | 1.22 (replay, 16 steps a launch) | 4.47 | 4.41 | 4.63 |
| 256-node dependent chain (us per node) | 1.02 (replay) | 1.02 | 1.02 | 1.12 |
| 256 branches and a join (us per step) | 47.9 (replay) | 1001.7 | 997.4 | 999.0 |
| 16 × 16 wavefront (us per step) | 57.5 (replay) | 57.1 | 57.1 | 64.5 |
| 256-node chain rebuilt every time (us per node) | 3.92 (replay) | 2.50 | 2.54 | 3.40 |
| The same, only its captures changed (us per node) | 1.94 (replay) | 1.43 | no update | no update |
| The same values, handed over by the first kernel (us per node) | 1.06 (replay) | 1.05 | 1.05 | 1.15 |
| 16-stage AXPY pipeline over 2^20 floats (us per step) | 231.9 (replay) | 233.1 | 233.1 | 231.6 |

The third row's gain is one kernel that does nothing, which the replay records before the branches.
Added by hand to the raw CUDA graph, with one more after the join, it brings that graph to 51.8 us.

## Documentation

[docs/README.md](docs/README.md) lists every page of the manual; start with
[the introduction](docs/getting_started/INTRODUCTION.md). Contributors read
[docs/CONTRIBUTING.md](docs/CONTRIBUTING.md).

## Licence

SushiRuntime is open source under the Apache License 2.0; see [LICENSE](LICENSE). Third-party
components keep their own licences, listed in [NOTICE.md](NOTICE.md).
