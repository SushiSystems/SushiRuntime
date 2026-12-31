# cli

The `sr` command line interface. `sushiruntime/` parses commands and holds this repository's
build policy; the generic machinery (config loading, console, process runner, CMake driver)
comes from sushicore, its own repository and a PyPI package. `tests/` is the pytest suite:
`cd cli && python -m pytest -q`.

## sushiruntime/config.py

Configuration is layered, lowest precedence first: built-in defaults, `config.toml`,
`config.local.toml`, then `SR_*` environment variables. The active platform's
`[tool.<platform>]` table is merged over the common `[tool]` table, so one file describes both
Linux and Windows.

The generic build-tool schema, the settings of the SYCL toolchains and the skeleton that loads the
layers live in sushicore. `Config` inherits them from `StackConfig` and adds what this repository alone
reads.

`PROFILE` is how SushiRuntime describes itself to the shared machinery. Unlike the heads of
the stack it names no siblings: it is the bottom. sushicore derives the variable of each toolchain
setting from the prefix, such as `SR_SYCL_TOOLCHAIN` and `SR_LLVM_ROOT`; `extra_env_overrides` names
only the three variables of the contenders.

The setting `toolchain` chooses the SYCL compiler, and `llvm_root`, `acpp_exe`, `icx_compiler`,
`oneapi_root` and `sushisycl_root` name its files. [sushicore's page](https://github.com/SushiSystems/SushiCore/blob/main/docs/architecture/SYCL_TOOLCHAINS.md)
says how each is found when its setting is empty, and what a toolchain gives the environment and an
AddressSanitizer build. No file of this CLI compares toolchain names. `sr toolchain`, `sr setup` and
`sr doctor` are sushicore's commands. A module that builds SushiRuntime as a package hands it its own
toolchain, which wins over these files.

`cuda_root`, `kokkos_root` and `taskflow_root` serve `sr bench graph_runtimes --contenders` only:
the CUDA toolkit whose `bin/nvcc` builds the contenders, a Kokkos install holding
`lib/cmake/Kokkos`, and the root of a Taskflow checkout, the folder above its `taskflow` headers. Empty, the CUDA
toolkit is `CUDA_PATH`, and the other two are `third_party/kokkos-install` and
`third_party/taskflow` below the first SushiSystems home that holds them. `SR_CUDA_ROOT`,
`SR_KOKKOS_ROOT` and `SR_TASKFLOW_ROOT` override them.

## sushiruntime/console.py

The module is a thin wrapper around sushicore. The theme, icon and renderer logic and its
`[cli]` config schema live there, shared with every other Sushi CLI; sushicore's README says
how to change colours.

The console is built lazily, by `sushicore.cli_console.LazyConsole`. Constructing it needs
this repository's `cli/` directory, and locating that fails outside a checkout. Building at
import time would make every `sr` invocation abort with "Not inside a SushiRuntime project",
`sr --help` included, which Typer can serve with no project at all. Module attributes resolve
on first access through PEP 562, so importing the module never touches the filesystem or the
project layout.

## sushiruntime/env.py

sushicore's `StackBuildEnv` gives the environment every cmake, ctest and program of this CLI runs
under: the toolchain's script or `vcvars64.bat`, read once per tree and cached there, and the folders
of the toolchain and of the vcpkg ports. This module adds what SushiRuntime alone needs.

On Linux it names `.config/sanitizers/lsan_suppressions.txt` in `LSAN_OPTIONS`, unless the caller set
the variable. LeakSanitizer reports at the exit of the process, so a third-party library that leaks its
one-time setup would fail a program whose tests passed.

The toolkits of the GPUs come from sushicore as well: the CUDA and the ROCm release `sr setup` installed
for the machine's cards, on Windows and on Linux. `StackBuildEnv` names a ROCm toolkit in `ROCM_PATH` and
puts its folders behind the ones the caller has, so `cmake/gpu/Rocm.cmake` finds it at the configure and the
HIP adapter finds its runtime at the run. A `ROCM_PATH` the caller set is kept.

So does the OpenCL driver of the processor. `cli/sushistack.deps.toml` pins it, `sr setup` downloads it
where the toolchain needs one and the processor has none, and `StackBuildEnv` points the OpenCL loader of what `sr` starts at it. A
program started without `sr` does not see it. `sr doctor` names the driver in use in its `processor` row.

## sushiruntime/services/diag.py

Read-only troubleshooting. When a build picks the "wrong" compiler or a path looks off,
`sr config` answers what the CLI resolved and where each value came from (default,
`config.toml` or an environment override), and `sr env` answers which environment cmake and
ctest run under. Both are `sushicore.diag.Diagnostics`. What this file supplies is
SushiRuntime's own: the sanitizer build tree, which no other module in the stack has, and
which is why `sr env` takes a flag the others do not.

## sushiruntime/services/discovery.py

The walk over the build tree is shared; see `sushicore.discovery.ExecutableIndex`. This module
gives it the directories to prune, and it does not spell them out either. They are
the sibling checkouts `PROFILE` already names, because a module that builds a dependency
in-tree must not offer that dependency's executables as its own. `program_in()` finds a benchmark
program by its name in the one folder it lies in, with or without `.exe`.

`sr run --pick` offers the built examples, each with its description, and `--all` offers every
program; `--sort` is its hidden alias, announced through `ALIASES.flag_announcer`. `run.py` passes `ExampleCatalog.in_project(root)` to the shared
`resolve`, which does the choosing; this module adds nothing to it.

## sushiruntime/services/packaging.py

Packaging is the release action: install to a prefix, then archive that prefix. It does not
check whether the result works. That question has a pass or fail answer and so belongs with
the tests, as `sr test --label package`, which installs to the build tree's own stage
directory and then builds and runs a consumer against it with nothing else on `PATH`.

The prefix is emptied before each install, so `stage_tree.py` marks a folder it staged with `.sr-stage` and
never empties the checkout, the home folder or the build tree. A folder of the caller's with files and no
mark is emptied only with `--force`; the CLI's own `build/dist` always is.

## sushiruntime/services/build_trees.py

A tree is `build/<toolchain>-<type>` with the words of its flags behind it, such as
`build/intel-llvm-debug`, `build/sushisycl-release` and `build/oneapi-release-asan`, so a switch of the
toolchain or the type finds the objects where it left them. A tree that an earlier release configured
without the toolchain or with the flags in front, `default-debug` or `distributed-release`, is used on. The
type picks the tree, so switching type recompiles nothing. Debug is the
default for `build`, `test`, `run` and `env`; `bench` and `package` default to Release. `--type`
picks another tree, and `--build-dir` names a tree outright: `build`, `test` and `package` take it, and
each refuses a tree another toolchain built.

`--distributed` is part of the tree's name: `build/<toolchain>-<type>-distributed`, and
`build/<toolchain>-release-asan-distributed` beside a sanitizer. `build`, `test`, `run`, `bench`, `package` and
`clean` take it. A command without it works in the plain tree with the layer off.

`--runs-on any-machine` adds `any-machine` to the name the same way, through sushicore's `PurposeSwitch`
and the CMake variable `SR_ANY_MACHINE`. `build`, `test`, `run`, `bench` and `package` take the option,
and `package` takes that tree unless told otherwise. `SUSHI_RUNS_ON` and the `runs_on` key of the config
choose for every command that names nothing.

### The ASan tree

AddressSanitizer builds go to an isolated `build/<toolchain>-release-asan` tree, kept apart from the CUDA
trees so that neither clobbers the other. ASan forces CUDA off, because the CUDA Unified Runtime
adapter's `urVirtualMemReserve` collides with the virtual address range ASan reserves. The
tree stays a Release build and never sets `SR_THREAD_SANITIZER`; TSan and ASan cannot coexist. For the same reason `sr run --asan`
pins the run to the OpenCL CPU device, so the SYCL runtime never loads the CUDA adapter.

On Linux the tree carries UndefinedBehaviorSanitizer as well, with
`-fno-sanitize-recover=undefined`, so undefined behaviour stops the test that hit it.

## sushiruntime/services/compiler_choice.py

A build takes the toolchain's compiler, unless a setting or `SUSHISTACK_CXX` names one. When it is
missing the build stops and says what to do: on Windows how to install it, by a command or a setting, on Linux
with the ways out, another toolchain or `--force`, which falls back to `clang++`.

The ASan flags are those of the toolchain whose compiler builds the tree. oneapi names compilers to take in
place of icpx, and [sushicore's page](https://github.com/SushiSystems/SushiCore/blob/main/docs/architecture/SYCL_TOOLCHAINS.md) says which and why, and what each Windows flag is for.

## sushiruntime/services/cmake_arguments.py

### GPU backend and toolchain

GPU backend selection is delegated to CMake, `cmake/gpu/DetectGpu.cmake`, on every platform. It
resolves the vendor: nvidia to cuda, amd to rocm, intel, or cpu. "auto" targets the vendors
that have hardware here and a toolkit, or tools the SYCL toolchain brings itself, as
`sushisycl` does for NVIDIA. Where nothing answers it builds the
portable CPU/OpenCL path, so a missing CUDA toolkit does not hard-fail with "cannot find
libdevice". "cpu" forces that path, and ASan selects it. DetectGpu is the single
source of truth; the CLI does not probe nvcc itself.

Windows is not pinned to "cpu". The host compiles `-fsycl-targets=spir64,nvidia_gpu_sm_89`
with the bundled intel/llvm and the installed CUDA toolkit, and `hub install` offers that
toolkit as a component. A pin would provision a toolkit the build could never use, and would
make the two CLIs of a workspace disagree about one machine, since SushiEngine passes no
backend and gets "auto". Detection is one question with one answer, asked in one place.

`StackConfig.kernel_targets()` of sushicore names the architectures a build compiles for, from the levels of
`sr devices` or from the build above. They reach CMake as `SR_MACHINE_CUDA_ARCH` and `SR_MACHINE_AMD_ARCH`,
and an empty one is passed too, since CMake probes for the cards of a vendor it is told nothing about.

`SR_AMD_ARCH` of the environment states the AMD GPU ISAs, one or a list, over those levels, and reaches CMake
as the option of the same name. Without it each configure forgets the ISAs the one before it found, so a
card put in or taken out reaches the tree. A build for any machine reads
neither: `cmake/gpu/PortableDevices.cmake` asks the SYCL toolchain which devices reach every GPU it supports,
and a missing toolkit stops the configure, unless the toolchain has tools of its own for those GPUs.

`-DSUSHI_SYCL_TOOLCHAIN` is passed on every configure, so that CMake does not infer the toolchain from
the compiler's name: a clang++ is the compiler of intel-llvm and of sushisycl.

`CMAKE_CXX_FLAGS` holds `K_BASE_CXX_FLAGS`, which is empty, and the ASan flags of an ASan build.
It carries no `-fsycl`: `sushi_sycl_target()` of sushicore gives the device pass to the units that
instantiate a kernel, in the toolchain's own way. A Windows configure always passes the entry, so a tree
configured with other flags there is rewritten to these. On Linux only an ASan build passes it.

`ConfigureRequest` holds what a build asks the configure for, and `configure_command()` writes it: the
arguments every system states, those of the system, then those of a sanitizer and of `--lean`. The stamp
reads the same request.

### K_SANITIZER_BENCHMARKS

The benchmark binary installs a global `operator new` and `operator delete` replacement to
count allocations (`tests/surface/api/graph/benchmark_dynamic_graph.cpp`), which is the
same thing AddressSanitizer replaces. On Windows the two collide as a duplicate-symbol link
error. Excluding the suite is right in any case: ASan's redzones and quarantine make its
timings and allocation counts meaningless, so an ASan benchmark run would report numbers
nobody should read. The sanitizer lane exists for correctness; the benchmark lane runs
uninstrumented. A ThreadSanitizer build on Linux leaves the suite out for the same reason: the
TSan runtime defines `operator new` too, and the link fails on the duplicate.

## sushiruntime/services/configure_stamp.py

The stamp holds what the last configure of a tree was given: the toolchain, the full path of the
compiler, the backend, the AMD ISAs and the ROCm toolkit of the environment, the folders of the library
packages, the flags and the options of the command line. A build whose stamp differs configures the tree again. The build type is not in it, since the type
picks the tree.

A build tree with no stamp, from before the stamp existed or from a hand-run cmake, is
reconfigured once so that the tree is known to match the requested configuration.

## sushiruntime/services/build.py

A build never removes a tree. It refuses one that CMake cannot change in place, and the message says how
to go on: a tree of another toolchain (`sushicore.toolchain_tree.refuse_another_toolchain`), and a tree
of another build type or generator, for another source folder, moved from the path it was configured at, or
a plain tree configured with the distributed layer on (`sushicore.tree_guard.refuse_unfit_tree`).
Changed flags, options, packages and devices are configured in place.

Every configure passes the compile and link launchers of the memory gate
(`sushicore.build_admission.launcher_defines`), through ccache when `ccache_exe` or `PATH` has it.
The compile gets `--parallel` with the count of `--jobs`, else of the `build_jobs` key, else the
hardware threads, and a stop
file in `build/build_gate/` makes the build refuse to start. `sr build --report` prints the time
and the peak memory of each kind of build edge, and writes `build_report.json` into the tree.

## sushiruntime/services/bench.py

`sr bench` runs every program under `tests/` of the tree whose name holds `_benchmarks`, in name order, and
fails when one fails. `sr bench <scenario>` runs a program of `applications/benchmarks` with the options
after `--`. `program_bench.py` runs a scenario that is one program; `graph_runtimes_bench.py` runs the
comparison with other runtimes, one process per row, and builds its contenders with `--contenders`.

## sushiruntime/services/run.py

`sr run` starts one program of a built tree and returns its exit code. A program of the ASan tree runs on
the OpenCL CPU device without the leak check, unless the environment says otherwise.

## sushiruntime/services/testing.py

A test carries its size as a CTest label, `small`, `medium` or `large`, which
`cmake/SushiRuntimeTests.cmake` takes from the prefix of its suite, and the folder name of its module.
`sr test --label` selects a size and `sr test --module` a module, each as an exact match; without either
every size runs. A `quarantined` test runs only when that label is asked for, and `package` is the label
of the check that builds a consumer of the installed library.

The tests run with `SYCL_CACHE_PERSISTENT=1` and `SYCL_CACHE_DIR` at `sycl_cache/` in the build tree, unless
the environment already sets them. DPC++'s CPU device compiles a kernel at its first launch in each SYCL
context, and every `Runtime` has contexts of its own, so a test that makes several runtimes would compile
the same kernels for each. `sr bench` and `sr run` leave the cache as the environment has it, so a
benchmark's first run holds the compile time a user meets.

## sushiruntime/services/run_environment.py

`ctest` spawns the test binaries, so it hits the same run-time Unified Runtime mismatch as
`sr run` and `sr bench`, and all three neutralize setvars' `LD_LIBRARY_PATH` for the oneAPI build. They also clear
an inherited `CUDA_LAUNCH_BLOCKING`: a stray `CUDA_LAUNCH_BLOCKING=1` serializes every kernel
and silently breaks the async overlap tests.

## sushiruntime/services/library_packages.py

`sr` links SushiLog as a built package and never compiles it. Before the configure,
`build` asks `cfg.sushi_packages` for the packages of its closure, with the compiler the build
uses, and passes `-D<Package>_DIR` for each to CMake; no `-D<NAME>_DIR` reaches CMake for a
packaged library. The packages take the build type sushicore's `package_build_type`
names: release for every type but `relwithdebinfo`. ThreadSanitizer cannot see a synchronisation inside
a library built without it, so for a `tsan` tree SushiLog and SushiProfiler are built as `relwithdebinfo`
packages with `--sanitize thread`. No other build passes an option to a library.

The run-time folders of the packages go first on `PATH` (Windows) or `LD_LIBRARY_PATH` (Linux)
for the build, and `build` records them in `.sushiruntime_package_dirs.json` in the tree, so
`test`, `bench` and `run` put the same folders on the path without resolving again.

Each package reaches CMake through a folder of the runtime's own, which sushicore's package mirror keeps as a copy of the chosen package: a file whose bytes did not change keeps its
time, so a new digest compiles again only what includes a changed header, and the tree is never
cleaned for it.

`build --build-dir <path> --lean` and `package --build-dir <path>` are the contract a consumer's
package build runs. `--lean` builds no tests, examples or benchmarks. `SUSHISTACK_CXX` names the
compiler that outranks the configured one, on both platforms.

## sushiruntime/services/surroundings.py

`build`, `test`, `bench`, `run`, `clean`, `docs`, `package` and the `container` services take an
optional `surroundings` argument: the console they print through, the runner that spawns their
commands, the checkout, the configuration and the provisioner of library packages. A part left out is
the CLI's own. A caller of the Typer app hands the same object in
as the app's context object (`CliRunner().invoke(app, args, obj=surroundings)`), and every command
of these services but `docs` passes it on. The tests build it from
`sushicore.console_memory.RecordingConsole` and `sushicore.proc_memory.RecordingRunner`, so a
command runs to the end and the test reads the commands it recorded.

## tests/conftest.py

`sushiruntime` imports sushicore, the shared core underneath every Sushi CLI, at module load,
so the suite cannot be collected without it.

The tests run against the real package, installed in the environment or sitting next door,
and not against a hand-written stub. A stub has to grow every time sushicore does, and a test
can end up pinning the imitation and not the contract, by asserting on an attribute only the
fake has.

## tests/test_console_lazy.py

Tests of the lazy console. They guard against a console built at construction or at import: that
build calls `config_dir()`, then `find_project_root()`, and raises `SystemExit` outside a
checkout. Because `cli.py` imports console transitively, every `sr` invocation would end with
"Not inside a SushiRuntime project", including `sr --help`, which Typer can answer with no
project.

The lifecycle lives in `sushicore.cli_console.LazyConsole`, one copy for every Sushi CLI. The
tests build a `LazyConsole` over a resolver they give it, one that exits like `config_dir()`
outside a checkout and one over this CLI's own `config_dir()`, so none of them reloads the
process-wide `sushiruntime.console` or changes the working folder.

## tests/test_docker.py

`sr container` runs Docker through `sushicore.proc.Runner` and has no subprocess runner of its
own. A private runner gets three things wrong that `Runner` gets right: it prints
`" ".join(cmd)`, which quotes an argument with a space wrongly; it passes the bare "docker"
name as `argv[0]` where a resolved path belongs; and it lets a missing docker binary raise
Python's file-not-found error in place of the shared not-found guidance.

The tests pin what `docker.build` and `docker.run` hand to it: the argv of `build` without a flag and
with both, the argv of `run` without a flag and with each of its two, and that the interactive
`docker run -it` invocation still lets `Runner.run` inherit this process's stdio exactly as `subprocess.run(cmd, cwd=str(cwd))` did.

## tests/test_gpu_backend_delegation.py

Detection is one question, asked in one place, on every platform.

The tests guard against a CLI that forces `-DSR_GPU_BACKEND=cpu` on Windows. The workspace's
intel/llvm bundle compiles `-fsycl-targets=spir64,nvidia_gpu_sm_89` against the installed CUDA
toolkit, so a forced "cpu" leaves a provisioned toolkit unused, and it makes two CLIs disagree
about one machine: SushiEngine passes no backend and gets the "auto" of
`cmake/gpu/DetectGpu.cmake`.

Both CLIs delegate to that file. The tests pin the delegation and not the answer, because the
answer is the part that depends on the machine.

## tests/test_gpu_backend_resolution.py

GPU backend selection resolves a set of vendors and drops the ones with no hardware.

The tests guard against electing one vendor: an if/elseif chain that looks for nvcc and, having
found it, never looks for ROCm builds a machine that holds both cards for one of them. That is
the guess `gpu/Cuda.cmake` refuses to make between two NVIDIA cards, made one level up.
Selection is a set, and the tests pin
both halves of that: every requested vendor is targeted, and a vendor whose hardware never
answers drops back out and does not poison the build with a triple it cannot fill.

The probes are steered, not mocked, and the host is cut out of the answer. Every
`find_program` in `gpu/` is disarmed by turning off the system search paths
(`CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH` and `CMAKE_FIND_USE_CMAKE_SYSTEM_PATH`), so a probe
succeeds only where a test preset its cache variable. Otherwise `find_program(nvcc)` and
`find_program(nvidia-smi)` answer from whatever the host has installed, the machine running
the suite decides the result, and a developer with a CUDA toolkit installed sees different
selections than CI does; the decline tests would pass or fail depending on whose machine ran
them. Presetting `SR_NVCC` and `SR_HIPCC` is what `find_program` already honours, and
presetting `SR_CUDA_ARCH` and `SR_AMD_ARCH` is the documented way to state an architecture
without probing for one, so a test can put a vendor in either state without owning a card.

## tests/cmake_runs.py

`configure_project` and `run_script` run CMake for the tests of the CMake files. The configure names a
generator, because without one CMake on Windows searches the machine for Visual Studio at every call.

## tests/test_gpu_probe_paths.py

The file covers two ways the GPU probes read the machine wrongly, both silent. A bad regex
accepted a malformed line and produced a plausible-looking architecture. An unexpanded glob
found no toolkit and reported the machine as CPU-only. Both then flowed into a build that
compiled and ran, which is why they needed a test and not a fix alone.

`sushiruntime_gpu_versioned_prefixes` is exercised directly against fabricated install trees.
The regex is exercised against the same construct `gpu/Cuda.cmake` uses, not by driving
nvidia-smi, because the inputs that matter are the ones no real driver on the machine emits.

The file has three groups of tests: the compute-capability regex, versioned toolkit prefixes,
and publishing the resolved architecture. In the third, `_publish` reports the cache value
under the key `PUBLISHED=`. The key is not `ARCH=`, because `resolve_arch`'s own diagnostic
ends with it ("-> SR_CUDA_ARCH=89"). Reading the first matching line found that message in
place of the published value and reported the number that had just been thrown away.

## tests/test_compiler_resolution.py

The tests hold which compiler a build takes on each system, the message that names what installs a
missing one, and that a substitute for icpx takes its own sanitizer flags. What a toolchain answers is
tested in sushicore.

## tests/test_cmake_arguments.py

The tests hold that a configure states the ISAs of `SR_AMD_ARCH` and forgets the ones it found before when
the variable is not set, on Windows and on Linux alike.

## tests/test_configure_stamp.py

`sr build` skips the configure when the stamp of the tree matches. The tests hold that the toolchain,
the compiler, the library packages, the compiler flags, the AMD ISAs and the ROCm toolkit are in it: a
value left out changes nothing in the tree, and nothing says so. One more test holds that `SR_AMD_ARCH` is
in the key of the package a consumer's build reuses.

## tests/test_sycl_toolchains.py

The tests hold what `cmake/gpu/` and the installed package give each toolchain: the devices of the
vendors, spelled for its compiler, and what a consumer compiles for. They configure a project that
enables no language, with a compiler that is a path and packages that record how their commands were
called, so the four toolchains run on every machine. sushicore's modules are the installed ones, so a
function it renames or takes away fails here and not in the next build. A second project loads the two
files an install writes, as a consumer would. `SR_NVCC` is preset, so the options carry no CUDA folder
of the machine.

## tests/test_amd_agents.py

The tests hold how `cmake/gpu/AmdAgents.cmake` reads the three tools of a ROCm toolkit and what
`cmake/gpu/Rocm.cmake` compiles for. Each report is a text of the tool with two cards or a card and the GPU
of a processor in it, so they run without an AMD GPU. The processor's GPU is a device where it is the only
one, and is left out beside a card, NVIDIA's or AMD's; a build for it there would take a device pass for a
display adapter. The last test holds that `ROCM_PATH` is read the same way on Windows and on Linux.
