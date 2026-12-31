# Frequently asked questions

Short answers for a developer meeting SushiRuntime for the first time. Each one links to the
page that holds the detail.

## What is SushiRuntime?

SushiRuntime is a C++17 library that runs a graph of tasks on CPUs and GPUs through SYCL. You
declare which buffers each task reads and writes, and the runtime orders the tasks that conflict
and runs the rest in parallel. Start with [the introduction](../getting_started/INTRODUCTION.md),
read [the architecture](../architecture/ARCHITECTURE.md) for the layers underneath, and follow
changes in [the changelog](../reference/CHANGELOG.md).

## What do I need to build it?

You need Git, Python 3.11 or newer, CMake 3.29 or newer, a C++17 standard library and a SYCL 2020
compiler: SushiSYCL (the default), intel/llvm, AdaptiveCpp or Intel oneAPI DPC++. It can target NVIDIA, AMD
and Intel GPUs, or the CPU alone. `sr setup` installs the toolchain and libraries the repository
declares. The [installation page](../getting_started/INSTALL.md) lists the prerequisites.

## How do I build it and run the tests?

Run these from a shell; `sr doctor` reports what is missing on your machine.

```bash
git clone https://github.com/SushiSystems/SushiRuntime.git
cd SushiRuntime
pip install -e ./cli
sr setup
sr build
sr test
```

Without a local compiler, `sr container build` and `sr container run` give you a development
container. [The CLI guide](CLI_GUIDE.md) lists every command and flag.

## How do I use it from my own project?

After `sr build --type release`, install the tree with `sr package --runs-on this-machine`, add the prefix
to `CMAKE_PREFIX_PATH`, and link the exported target:

```cmake
find_package(SushiRuntime REQUIRED)
target_link_libraries(my_simulation PRIVATE SushiRuntime::SushiRuntime)
```

Kernels compile in your translation units, so those need a SYCL compiler. Pin the exact tag you
build against; see [version compatibility](INTEGRATION.md#version-compatibility) and the rest of
[the integration guide](INTEGRATION.md).

## Are results reproducible from run to run?

A replay with the same binary on the same device is byte-equal, whichever way the schedule
spread the work. The guarantee depends on floating-point settings: `SR_DETERMINISTIC_FP`, on by
default, forbids fast-math and FMA contraction in the runtime and in targets that link the
installed package. Do not add fast-math flags to your kernels.
[The integration guide](INTEGRATION.md) lists the flags.

## How do I see where a run spent its time?

A `RunReport` holds no timing. Add a `RunObserver` with `Runtime::add_run_observer()` to receive
the device time of each dispatch. A program that links SushiProfiler can call
`register_profiler_parts()` and read the same dispatches as spans, next to the runtime's own
zones. [The profiling guide](PROFILING_GUIDE.md) shows both.

## Can it spread work across several machines?

Yes. An optional master-worker layer sends individual tasks to workers over TCP, without MPI.
`sr build --distributed` turns it on. Compiled code does not cross the network, so each worker
must be built with the same named kernels. A task the master does not send runs locally. Read
the trust model in [the distributed guide](DISTRIBUTED_GUIDE.md) before you open a port.

## How does it relate to the other Sushi Systems parts?

SushiRuntime builds against SushiLog for logging and SushiProfiler for profiling. `sr setup`
fetches both and `sr build` builds them, so you do not clone them. SushiStack is the workspace tool: its `hub` command
provisions several Sushi checkouts at once, and `hub install-cli sushiruntime` installs `sr`.
You can build SushiRuntime without it. [The installation page](../getting_started/INSTALL.md)
shows both routes.

## How is it licensed?

SushiRuntime is open source under the Apache License 2.0, which allows commercial use.
[`LICENSE`](../../LICENSE) is the binding text. Third-party components keep their own licences,
listed in [`NOTICE.md`](../../NOTICE.md).

## Where do I report a problem?

Check [known issues](../backlog/README.md), then open a GitHub issue. Report a security problem
privately, as the [security policy](../../.github/SECURITY.md) describes, never in a public issue.
