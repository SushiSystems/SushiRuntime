# The SushiRuntime CLI

`sr` builds the library, runs its tests, runs the example programs and manages the development
container. It runs CMake, CTest and Docker with the toolchain paths it reads from two
configuration files. Every build and test in this repository goes through it.

For a first build, read [the introduction](../getting_started/INTRODUCTION.md).

## Requirements

- A SYCL 2020 compiler. `sr toolchain` or `-DSUSHI_SYCL_TOOLCHAIN` selects one of four:
  - `sushisycl`: SushiSYCL (`sushisycl++`), which compiles through the `clang++` of the intel/llvm
    bundle. The default.
  - `intel-llvm`: `clang++ -fsycl` from an intel/llvm release. The container image builds with a
    nightly of it.
  - `adaptivecpp`: AdaptiveCpp (`acpp`).
  - `oneapi`: Intel oneAPI DPC++ (`icpx` on Linux, `icx-cl` on Windows).
- CMake 3.29 or newer.
- hwloc.
- GoogleTest, for the tests.
- A C++17 standard library.

`sr setup` installs the libraries and the SYCL toolchain that `cli/sushistack.deps.toml`
declares. [SushiStack](https://sushisystems.io) (the `hub` CLI) does the same for several
checkouts at once.

Neither way needs the other. [`INSTALL.md`](../getting_started/INSTALL.md) gives the standalone
route and the SushiHub route in order.

## Installing the CLI

The CLI is a Python package in `cli/`. It installs two names for one command: `sr` and
`sushiruntime`. The examples below use `sr`.

```bash
pipx install ./cli               # or:  pip install ./cli   (inside a venv/conda env)
```

With SushiHub, `hub install-cli sushiruntime` does the same as an editable install.

To remove it:

```bash
pipx uninstall sushiruntime-cli
```

### Where the CLI reads its paths

- `cli/config.toml` is committed and holds the defaults every machine shares.
- `cli/config.local.toml` is ignored by git and holds one machine's absolute paths: the oneAPI
  and Visual Studio roots, the vcpkg location, the compiler executables.

`sr setup` writes `config.local.toml`; with SushiHub, `hub install` writes it for every
checkout of a workspace. To set paths by hand, copy the commented Windows block of `config.toml`;
both files use the same `[tool.<platform>]` sections.

`sr config` prints the resolved values and the source of each.

## Command overview

| Command | Does |
| --- | --- |
| `sr toolchain` | Chooses the SYCL toolchain: `intel-llvm`, `adaptivecpp`, `oneapi` or `sushisycl` |
| `sr devices` | Shows what each GPU and the processor are used for, or changes it |
| `sr build`, `test`, `run`, `bench`, `clean`, `docs` | Build, test, run and document the C++ project |
| `sr backlog`, `design` | Read and change the backlog in `docs/backlog/` and the design topics in `docs/design/` |
| `sr map` | Shows which module depends on which, in a window or as a list |
| `sr package` | Installs the Release tree built for any machine to a prefix and archives it with CPack |
| `sr container` | Builds and runs the development container |
| `sr config` | Prints the resolved configuration |
| `sr env` | Prints the environment builds run under |
| `sr setup` | Installs what this checkout needs to build |
| `sr doctor` | Reports whether this machine is ready to build |
| `sr link`, `unlink` | Record this checkout in a SushiStack workspace, or remove it |

Every command takes `--help`. `sr container` with no subcommand prints the help of its group.

`sr --version` prints the CLI's distribution name and version. `sr --describe` prints every
command and its options as JSON, for a tool that drives the CLI.

`sr doxygen` and `sr docker` are hidden aliases of `sr docs` and `sr container`, and
`sr run --sort` is a hidden alias of `sr run --pick`, until 2027-03-25. Neither `--help` nor
`--describe` lists them.

`sr --help` groups the commands under Toolchain, Project, Diagnostics and Container, and each
command's help ends with examples.

## `sr toolchain`

`sr toolchain <name>` records the choice in `cli/config.local.toml`. Every later `sr build`
passes it to CMake as `-DSUSHI_SYCL_TOOLCHAIN`, derives the compiler from it and works in a tree of
that toolchain, `build/<toolchain>-<type>`, such as `build/sushisycl-debug`.

```bash
sr toolchain                  # list the toolchains and show which one is active
sr toolchain sushisycl        # SushiSYCL (sushisycl++), the default
sr toolchain intel-llvm       # intel/llvm (clang++ -fsycl)
sr toolchain adaptivecpp      # AdaptiveCpp (acpp)
sr toolchain oneapi           # Intel oneAPI (icpx, icx-cl)
```

For `sushisycl`, `sr setup` installs SushiSYCL: the package of its release, the
`clang++` it compiles through and, for an NVIDIA GPU, NVIDIA's `ptxas` and libdevice, whose licence it
asks for. It installs no CUDA toolkit. Its kernels run on the CPU without a further driver, and on the
GPUs `SR_GPU_BACKEND` resolves.

To use a build of your own, name its prefix as `sushisycl_root` under `[tool.windows]` or
`[tool.linux]` in `cli/config.local.toml`, where `sr setup` writes the one it installed, or in the
environment variable `SR_SUSHISYCL_ROOT`; in a SushiSYCL checkout `sy build --type release` and then
`sy package --no-archive` install one into `build/dist`.

The trees of the toolchain you leave stay until `sr clean` removes them: `sr clean --type debug
--toolchain oneapi --yes` names one, and `sr clean --yes` removes those of every toolchain. The
environment variable `SR_SYCL_TOOLCHAIN` overrides the recorded choice for one command.

## `sr build`

Configures when needed and builds the library, its tests, the examples and the benchmarks.

```bash
sr build                  # Debug build (the default), in build/<toolchain>-debug
sr build --type release   # Release build, in build/<toolchain>-release
sr build --type asan      # AddressSanitizer, in build/<toolchain>-release-asan, CUDA off
sr build --distributed    # also compile the distributed module
sr build --no-test        # skip the test programs (SR_BUILD_TESTS=OFF)
sr build --jobs 8         # compile with eight parallel jobs
sr build --keep-going     # after an error, go on with every step that does not need it
sr build --report         # print the time and peak memory of each kind of build edge
sr build --lean           # no tests, examples or benchmarks, as a package build of the runtime
sr build --build-dir build/mine  # build in this tree, below the checkout, not the type's tree
sr build --force          # on Linux, fall back to clang++/clang when the selected
                          # toolchain's compiler is missing
```

`--type` (`-t`) takes `debug`, `release`, `relwithdebinfo`, `asan` or `tsan`. Each type builds
in its own tree, `build/<toolchain>-<type>`, so switching type recompiles nothing; the `asan` type
builds into `build/<toolchain>-release-asan` with CUDA off, and `tsan` into
`build/<toolchain>-relwithdebinfo-tsan` on Linux. A tree that an earlier release configured as
`default-<type>` or `asan-release` is used on. A configure that would give a tree another type than the one cached in it is refused. `test`,
`run` and `env` take `--type` too and default to Debug; `bench` and `package` default to Release.

A build compiles for the GPUs whose level in [`sr devices`](#sr-devices) is `build` or above, on Windows and
on Linux, with no option. `sr setup` installs what each needs: the ROCm toolkit for an AMD card, and for an
NVIDIA card the CUDA toolkit, of which `sushisycl` takes `ptxas` and libdevice alone. Without a choice of yours
that is every card, and the GPU inside a processor when it is the only GPU; beside a card it would add a device pass
to every kernel. `sr devices integrated build` adds it, and `SUSHI_DEVICES` says it for one command, also for
a card that is not here: `SUSHI_DEVICES=3080,gfx1200`. `SR_AMD_ARCH` in the environment states the AMD ISAs
over the choice. `sr build --type asan` compiles for no GPU.

`sr build --runs-on any-machine` compiles for every GPU the SYCL toolchain can reach, in a tree of its own,
`build/<toolchain>-<type>-any-machine`. Neither `sr devices` nor `SR_AMD_ARCH` has a say in it. It compiles each kernel
once per GPU generation, so it takes longer, and it stops when what a maker's cards need is missing. Only
`sr package` needs it, and that command packs `build/<toolchain>-release-any-machine` unless told otherwise:

```bash
sr setup --runs-on any-machine   # once: for NVIDIA and for AMD, whatever cards are here
sr build --type release --runs-on any-machine
sr package
```

`setup`, `build`, `test`, `run`, `bench` and `package` take `--runs-on this-machine | any-machine`. `SUSHI_RUNS_ON` in the
environment and `runs_on` in `cli/config.local.toml` set it for every command, and the option wins over both.
The rounding and the optimisation of the kernels are the same in both.

`--jobs N` (`-j N`) passes `--parallel N` to the compile step. Without it the job count is
the `build_jobs` key of `[tool]` in the config, else `CMAKE_BUILD_PARALLEL_LEVEL` when that is set, else
the hardware threads. Every compile and link runs
behind a memory gate, which admits it when its measured peak fits in the free memory or when nothing
else runs. Creating `build/build_gate/stop` makes the gate refuse every edge until the file is
deleted.

`--report` prints the wall time and, per kind of build edge, the count, the total and longest time and
the largest peak memory the gate has measured for that kind in any tree. The lowest free memory of the
run, the slowest edges and the heaviest units follow. It writes the same into `build_report.json` in
the tree.

The ASan tree leaves the benchmark programs out. They replace the global `operator new` and
`operator delete` to count allocations, which AddressSanitizer also replaces; on Windows the
two collide at link time. Run benchmarks from a Release tree: `sr build --type release`, then
`sr bench`.

AddressSanitizer on Windows needs an intel/llvm bundle that ships compiler-rt. When the toolchain has
no `clang_rt.asan*` under `lib/clang/<version>/lib`, `sr build --type asan` stops with a message
before it configures, and a newer bundle is the fix. The CLI handles three more details there:

- It passes `-Xarch_host -fsanitize=address`. `-fsycl` compiles a translation unit for the
  host and for the SPIR-V device, and no device AddressSanitizer exists; the unqualified flag
  draws a `-Woption-ignored` that `-Werror` turns into a failure.
- It defines `_DISABLE_STL_ANNOTATION=1`. MSVC's STL container annotations need `stl_asan.lib`,
  which ships with a Visual Studio component and not with the compiler. Container-overflow
  detection inside STL containers is lost; heap overflow, stack overflow, use-after-free and
  double-free are still detected.
- It passes `-fsanitize-address-use-after-return=never`, so use-after-return detection is off
  on Windows. With it on, a `throw` from inside a `catch` handler faults in the MSVC unwinder.

ThreadSanitizer is built only by `--type tsan` outside Windows, which passes
`-DSR_THREAD_SANITIZER=ON`; no other type implies it. See `cmake/Sanitizers.cmake`.

## `sr test`

Runs tests through CTest. `--label` (`-l`) picks one label:

```bash
sr test                          # small, medium and large (the default)
sr test --label small            # one size: small, medium or large
sr test --label quarantined      # the intermittent tests the backlog names
sr test --label package          # install to a prefix, then build and run a consumer
```

`tests/README.md` gives what each size may use and its time limit.

The `package` label checks the installed package from outside. It installs the built tree to a
prefix, then configures, compiles and runs `tests/package/` against that prefix with nothing
else on the path. A missing export, a leaked private flag or a header the install rule forgot
fails there. It configures and compiles a second CMake project, and a run takes about 20 s on
the test bed.

```bash
sr test --filter 'Small_OffloadGate.*'           # only the cases the GoogleTest filter names
sr test --type release                           # run the Release tree instead of the Debug one
sr test --asan                                   # run the AddressSanitizer tree (--type asan)
sr test --distributed                            # run against a build made with --distributed
sr test --module scheduler                       # the tests of one module, whatever their size
sr test --repeat 50                              # re-run each test up to 50 times, stop on the first failure
sr test --jobs 3                                 # run at most 3 tests at once
sr test --build-dir build/mine                   # run the tests of this tree, not of the type's
```

`--filter` (`-f`) is a GoogleTest filter over `Suite.Case` names: globs joined by `:`, then `-` and the
globs to leave out. The command runs each shard whose program can hold such a case, with the filter
narrowed to it, and warns when no shard can; `tests/README.md` describes the shards. With `--module`
or `--label package` it runs every test of that label under the filter. A shard with no matching case
runs 0 tests and passes, so read the counts. `--repeat` (`-r`) uses CTest's `--repeat until-fail`, and
with `--filter` runs the cases of each shard that many times.

`--jobs` (`-j`) sets how many tests run at once: ctest gets it as `--parallel`, and a run with
`--filter` starts that many shards at once, the shards that need an accelerator one after another.
Left out, it is the `build_jobs` key, else the hardware threads less four, lowered to fit the free
memory.

The kernels DPC++ compiles for the CPU are kept in `sycl_cache/` of the build tree, so a later test
reads them from disk. Set `SYCL_CACHE_PERSISTENT=0` to compile them anew in every run.

`SUSHI_DEVICES` does not choose what the tests run on. With DPC++ `ONEAPI_DEVICE_SELECTOR=opencl:cpu` runs them on
the CPU alone.

For a GoogleTest option CTest does not expose, run the program with `sr run` and pass the
option after `--`.

## `sr bench`

Runs every `sr_<module>_benchmarks` program in `build/<toolchain>-release/tests/`, one after another.
`--type` picks another tree. A benchmark measures and is not a test, so CTest does not register these
programs.

```bash
sr bench                         # every benchmark program
sr bench --filter 'Benchmark_Steal*'  # passed to each program as --gtest_filter
sr bench --distributed           # run against a build with the distributed layer
```

`sr bench <scenario>` runs a scenario benchmark of `applications/benchmarks/` from the same tree
instead; what follows `--` goes to its program. `graph_runtimes` appends its rows to
`graph_runtimes.csv` in the tree unless the options name a `--csv`. Its program lists the rows the
options select, and each row runs in a process of its own.
`--contenders` also configures and builds the scenario's contenders, raw CUDA, Taskflow and
Kokkos, in `build/<compiler>-release-contenders` and runs each one's rows the same way.

```bash
sr bench graph_runtimes                                # SushiRuntime's rows
sr bench graph_runtimes --contenders -- --workload chain
sr bench cluster_transfer --distributed                # one worker, over loopback or a network
```

`cluster_transfer` waits for a worker that you start yourself, on this machine or another one.

[`applications/benchmarks/graph_runtimes/README.md`](../../applications/benchmarks/graph_runtimes/README.md)
lists the workloads, the options and the result file of the comparison, and
[`applications/benchmarks/cluster_transfer/README.md`](../../applications/benchmarks/cluster_transfer/README.md)
the two commands, the options and the report of the transfers.

## `sr run`

Runs a built executable. With no target it runs `target_bin` of the configuration, which is
`sr_surface_tests`.

```bash
sr run                              # run the default target
sr run sr_surface_tests                 # run a program by name
sr run --pick                       # pick one of the built examples
sr run --pick --all                 # pick from every program, tests and benchmarks included
```

The name is matched exactly first, then as a substring.

`--pick` prints a table of the examples the build registered in
`applications/examples/CMakeLists.txt`, in that order, each with the `@brief` of its source.
An example the build did not produce, such as the distributed demo in a build without
`--distributed`, is left out. `--all` lists every executable of the tree instead.

Everything after `--` goes to the program. Name the program when you pass it arguments, because without
a name the first word after `--` is taken as one:

```bash
sr run sr_execution_benchmarks -- --gtest_filter='Benchmark_GraphCompile.*'
sr run sr_surface_tests -- --gtest_shuffle --gtest_break_on_failure
```

`--distributed` runs the program from the tree `sr build --distributed` makes. The two programs of the
distributed demo are only there. They take their own flags the same way:

```bash
sr run sr_distributed_demo --distributed
sr run sr_distributed_worker --distributed -- --master 127.0.0.1:5555
```

`--type` picks the tree the program runs from, Debug by default, and `--asan` runs programs from
the AddressSanitizer tree.

## `sr clean` and `sr docs`

```bash
sr clean                         # list every build tree and remove none
sr clean --yes                   # remove every tree, the sanitizer ones included
sr clean --type debug --yes      # remove the plain Debug tree only
sr clean --type asan --yes       # remove the ASan tree only; --type tsan the TSan tree
sr docs        # build the API reference into build/docs/api-site/html
sr docs bundle --release 1.0.0   # pack the manual and the reference for docs.sushisystems.io
```

`sr docs` runs Doxygen with `.config/doxygen/Doxyfile`. Doxygen is not vendored: install it
(`winget install DimitriVanHeesch.Doxygen` on Windows, `apt-get install doxygen graphviz` on
Linux, `brew install doxygen graphviz` on macOS) or set `doxygen_exe` in
`cli/config.local.toml`. The command prints the install line when it finds no Doxygen. It writes
the HTML site and, in `build/docs/api-site/xml`, the XML the bundle carries.

`sr docs bundle --release X.Y.Z` runs the same Doxygen build, then packs the pages
`docs/publish.toml` lists, the files they link to and that XML into
`build/docs/bundle/docs-bundle-X.Y.Z.tar.gz`, with the archive's SHA-256 in a `.sha256` file
beside it. `--out` names another folder. The release is three integers, without the `v` of the
tag. The command stops with the page and the line when a published page links to a file that
does not exist. The archive's layout and the keys of `docs/publish.toml` are in
`DOCS_BUNDLE.md`, a reference page of the SushiCore repository.

## `sr package`

Installs a built tree to a prefix and runs CPack over it: the tree of `--type` (Release by
default) built for the machines `--runs-on` names (any machine by default), or the one
`--build-dir` names.

```bash
sr package                       # install to build/dist, then archive
sr package --prefix ../staging   # install somewhere else
sr package --prefix ../staging --force  # clear a directory sr did not stage
sr package --no-archive          # install only, skip CPack
```

The prefix is emptied before the install, so a file the current build does not produce cannot
stay from an earlier run. `sr package` therefore limits what it empties:

- It never stages into a filesystem root, the home directory, the project root, a directory
  above the project root, or the build tree being packaged or the folder that holds it.
  `--force` does not change this.
- A `--prefix` that does not exist, or is empty, is used as it is.
- A `--prefix` that holds files is emptied only when `sr package` staged it before, which the
  `.sr-stage` file it writes into every stage tree tells. Any other directory with files needs
  `--force`.
- `build/dist`, the default, is always emptied.

A refusal prints one error line and exits with code 1, and nothing is deleted. The same happens
when the old tree cannot be removed completely.

The build tree must be configured, so run `sr build` first. When the tree has no
`CPackConfig.cmake`, the archive step is skipped with a warning.

`sr package` produces the package and does not check it. `sr test --label package` checks it.

## `sr container`

`.config/docker/Dockerfile` holds an intel/llvm nightly bundle and the Intel OpenCL CPU runtime
on an `nvidia/cuda` base, so a build, with the CUDA backend, needs no compiler on the host.

```bash
sr container build              # build the image (intel-llvm + adaptivecpp toolchains)
sr container build --no-cache   # rebuild every layer, ignoring Docker's cache
sr container build --oneapi     # also install the Intel oneAPI DPC++ compiler (several GB)
sr container run                # start the container with the repository mounted
sr container run --admin        # run with --privileged --cap-add=SYS_ADMIN, for profiling
sr container run --no-gpu       # omit --gpus all
```

The `oneapi` toolchain is opt-in because of its size. After `sr container build --oneapi`,
`SR_SYCL_TOOLCHAIN=oneapi sr build` works inside the container; the CLI sources
`/opt/intel/oneapi/setvars.sh`. The image sets that variable to `intel-llvm`, because it holds no
SushiSYCL, and the variable wins over `sr toolchain`.

GPU passthrough needs the NVIDIA Container Toolkit on the host.

## `sr config` and `sr env`

```bash
sr config         # print the resolved configuration and the source of each value

sr env            # print the environment cmake, ctest and run subprocesses get
sr env --all      # every variable, not only the build-relevant ones (-a)
sr env --type release   # the environment of the Release tree
sr env --asan     # the environment of the AddressSanitizer tree
```

## `sr devices`

```bash
sr devices                   # list the GPUs and the processor with the level of each
sr devices 3080 main         # make this card the main device
sr devices integrated share  # add the GPU inside the processor
sr devices 9060 off          # leave a card out
sr devices --choose          # set every device in one view
```

The levels are `off`, `build`, `use` and `share`, and each includes the one before it. `sr setup`
installs the toolkit of every maker with a GPU at `build` or above, and a build compiles kernels for
those GPUs alone. A GPU at one of those levels whose toolkit is missing is named in a warning. On
`sushisycl` an NVIDIA card needs `ptxas` and libdevice in place of the CUDA toolkit. The choice is kept
in `devices.txt` under `~/.sushisystems` and holds for every Sushi program of this machine. `SUSHI_DEVICES` makes it for one process: with `SUSHI_DEVICES=cpu`, which a CI
job sets, `sr setup` installs no GPU toolkit. [sushicore's page](https://github.com/SushiSystems/SushiCore/blob/main/source/sushicore/devices/README.md)
describes the levels, the names and the rule that holds without a choice.

Setup and the build read the levels. A running program does not: it uses every device it holds
kernels for, so `main`, `use` and `share` are kept and change nothing there yet.

## `sr setup`, `sr doctor`, `sr link` and `sr unlink`

These four commands come from `sushicore` and work the same in every module CLI.

```bash
sr setup                          # install what this checkout needs, then run doctor
sr setup --dry-run                # list what would be installed and written; change nothing
sr setup --toolchain adaptivecpp  # also install this SYCL toolchain (repeatable)
sr setup --yes                    # answer yes to the LLVM download prompt

sr doctor                         # check the tools, toolchains and libraries a build needs
sr doctor --for test              # restrict the report to one check group

sr link --workspace <dir>         # record this checkout in a workspace's module registry
sr unlink --workspace <dir>       # remove it
```

`sr setup` reads two dependency fragments: the shared base that ships with `sushicore`, and
this repository's `cli/sushistack.deps.toml`. It installs into `~/.sushisystems` (set
`SUSHISYSTEMS_HOME` to move it) and writes the paths it found to `cli/config.local.toml`. A
toolchain already installed in the `dependencies/` tree of a SushiStack workspace counts as
present. `sr` does not read a `dependencies/` folder inside this repository.

`intel-llvm` and `oneapi` reach the processor through an OpenCL driver. On these two, where none runs on
it, `sr setup` asks for Intel's two licences and downloads one from PyPI, about 120 MB on Windows and 235 MB on Linux. A run that installs oneAPI downloads none, since oneAPI brings its own. Programs `sr` starts find it; others do
not. `sr devices cpu off` leaves it out, and the `processor` row of `sr doctor` names the driver in
use.

`sr doctor` exits non-zero when a check fails, and each failed row names the command that fixes
it.

`sr link` and `sr unlink` take the workspace from `--workspace`, then `SUSHISTACK_HOME`, then
the nearest parent directory that holds a `.sushistack` marker.

`hub install` from SushiStack provisions several checkouts at once.

## What the CLI passes to CMake

`sr build` configures with the options that
[the architecture page](../architecture/ARCHITECTURE.md#7-build-time-configuration) lists.
`sr env` prints the environment those commands run under.
