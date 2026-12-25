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

The config plumbing is domain-agnostic and shared by every Sushi CLI. The generic build-tool
schema (cmake, ninja and vcpkg paths) and the skeleton that loads the layers and writes the
`[tool]` section live in sushicore. This repository adds only the SYCL-specific fields.

`PROFILE` is how SushiRuntime describes itself to the shared machinery. Unlike the heads of
the stack it names no siblings: it is the bottom, and the owner of the toolchain bundle the
others borrow. It carries seven overrides of its own, for the toolchain selection no other
module makes. SushiRuntime is the module that selects a SYCL toolchain, so it is the one that
cares about the oneAPI, Intel and CUDA environment variables listed in `env_of_interest`.

`TOOLCHAINS` holds the names of the classes in `sushiruntime/toolchains/`, the same names
`cmake/sycl/Toolchains.cmake` declares; a test compares the two.

`INTEL_LLVM_BUNDLE_DIRS` names the directories an intel/llvm bundle may sit under, in
preference order. `hub install` writes `llvm-sycl`, the bundle SushiEngine configures with and
the one SushiStack builds the GPU adapters for (section 4 of `GPU_BACKEND_PROVISIONING.md` among SushiStack's design documents), so it comes first. `llvm-sycl-nightly`
is an older manual install. A `llvm_root` written into `config.local.toml` wins over both.

In `Config`, `llvm_root` is the root of the intel/llvm bundle (it holds `bin/clang++`) for the
intel-llvm and sushisycl toolchains, and `acpp_exe` is the AdaptiveCpp compiler for the adaptivecpp
toolchain. On Windows these are how the non-oneAPI toolchains provide a compiler;
`sr setup` and `hub install` discover them and write them to `config.local.toml`.
`sushisycl_root` is the prefix SushiSYCL is installed in, which a person writes.

`cuda_root`, `kokkos_root` and `taskflow_root` serve `sr bench graph_runtimes --contenders` only:
the CUDA toolkit whose `bin/nvcc` builds the contenders, a Kokkos install holding
`lib/cmake/Kokkos`, and the root of a Taskflow checkout, the folder above its `taskflow` headers. Empty, the CUDA
toolkit is `CUDA_PATH`, and the other two are `third_party/kokkos-install` and
`third_party/taskflow` below the first SushiSystems home that holds them. `SR_CUDA_ROOT`,
`SR_KOKKOS_ROOT` and `SR_TASKFLOW_ROOT` override them.

## sushiruntime/toolchains/

`SyclToolchain`, in `sycl_toolchain.py`, is what the CLI asks of a SYCL toolchain: its name and its
line in `sr toolchain`, its default compilers, whether it is installed and what installs it, the
folders its compiler and its libraries need on the search paths, the script a Linux build sources
first, the AddressSanitizer flags it takes and the compilers that sanitize in its place, and the `-D`
arguments it alone gives CMake. One class answers for each toolchain, `K_TOOLCHAINS` in `__init__.py`
lists them, and no other file of the CLI compares toolchain names. A toolchain is added by its class
and one entry of that list, beside its files in `cmake/sycl/`.

| File | Toolchain |
| --- | --- |
| `intel_llvm.py` | intel-llvm, the default |
| `adaptive_cpp.py` | adaptivecpp. acpp is C++-only, so the C slot holds a plain C compiler; the project builds CXX only, so nothing runs it |
| `one_api.py` | oneapi. It names setvars as its script, which puts its folders on the paths, so it names no folder |
| `sushi_sycl.py` | sushisycl, a SushiSYCL package and the clang++ of the intel/llvm bundle |

SushiSYCL is a package and no compiler of its own: its driver `sushisycl++` compiles the sources that
hold kernels, and the bundle's clang++ every other one. `sushisycl_root` (`SR_SUSHISYCL_ROOT`) names the
prefix the package is installed in; empty, it is `toolchains/sushisycl` below the first dependency root
that holds one. CMake gets it as `SushiSYCL_DIR`, which is part of the configure stamp, and its `bin`
folder goes on `PATH`, where the library loads its backends from. `sr setup` installs no SushiSYCL, so
the advice for a missing one names the setting.

`llvm_bundle.py` finds the clang++ of the intel/llvm bundle for the two toolchains that use it, and the
folder of its sanitizer DLLs.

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

A parent process cannot `source setvars.sh` or `call vcvars64.bat` and inherit the result. The
CLI runs those scripts in a child shell, dumps the resulting environment, and reuses that
dictionary for every cmake and ctest subprocess it spawns. Sourcing oneAPI's setvars is slow,
so the snapshot is cached on disk, keyed by the configuration that produced it. An unchanged
config skips the shell.

The cache key includes the toolchain, because the toolchain names the script that is
sourced: switching between intel-llvm and oneapi has to rebuild the snapshot. The folders of the
other toolchains are added to `PATH` after the snapshot is read, on every run. The key holds the resolved `llvm_root`, not the raw
setting. When the setting is empty the bundle is probed for, and swapping which bundle is
present has to invalidate the snapshot just as pinning a different one would.

On Windows every intel-llvm and sushisycl environment gets compiler-rt's `lib/clang/*/lib/windows` directory
on `PATH`. compiler-rt ships AddressSanitizer's runtime as a DLL beside its import library, so
an instrumented binary cannot start unless that directory is on `PATH`. The directory holds
nothing but compiler-rt, so it is inert for a build without a sanitizer. Adding it only for
`--asan` would leave `sr run` on an ASan binary failing with a bare "DLL not found".

On Windows with vcpkg the port's `bin` directory also goes on `PATH`. vcpkg's applocal
deployment copies a target's direct dependents next to it. A library pulled in transitively,
such as hwloc, reached through `sushiruntime.dll` and not by the test executable, can be
missing from a fresh build tree, and the binary then fails to start with a bare "DLL not
found". With the port directory on `PATH` any freshly built binary runs, whatever was copied
where. This does not replace deployment for a shipped build.

On Linux `_snapshot_linux` sources the script the selected toolchain names, which is oneAPI's
setvars for oneapi and nothing for the others. Sourcing setvars
for intel-llvm or adaptivecpp prepends oneAPI's lib directory to `LD_LIBRARY_PATH`. At run
time the binary then loads oneAPI's `libsycl` and `libur_loader` while the CUDA backend still
resolves the llvm-sycl `libur_adapter_cuda`. That Unified Runtime version mismatch segfaults
during SYCL device discovery, in `urVirtualMemMap`. The other toolchains
ship on `PATH` and need no setvars, so returning `None` keeps their environment clean.

On Windows a tree whose `CMakeCache.txt` resolved `rocm` also gets the toolkit's `bin` on `PATH`
and `UR_ADAPTERS_FORCE_LOAD` set (see `rocm_route.py`). The tree decides, not the machine, so a
tree that did not resolve `rocm` runs as it did. A `UR_ADAPTERS_FORCE_LOAD` the caller already set is kept. On
the first build the tree has no cache yet, so the build itself runs without them; no build step
needs them.

## sushiruntime/rocm_route.py

The ROCm route on Windows is three pieces that are installed apart: the toolkit (`rocm/<version>`
holding the `hipcc` compiler), device libraries the compiler can read (`rocm/devlibs-*`; the toolkit's
own bitcode is written by a newer LLVM than the SYCL compiler's) and the Unified Runtime HIP
adapter (`ur/hip-*`). `sr build --rocm` asks for the route, and `RocmRoute.discover` looks for
all three under the dependency roots and returns nothing unless every one is there, so a machine without the route builds as before.

CMake is told the paths as `SR_ROCM_PATH` and `SR_ROCM_DEVICE_LIBS`, so no path is written in
`cmake/gpu`. The vendor strategy stays in `cmake/gpu/Rocm.cmake`; this module only supplies
what that file needs. The ISA is `SR_AMD_ARCH` when the environment sets it, else
`Rocm.cmake` asks `hipInfo`. The route is part of the configure stamp, so installing or moving
it reconfigures the tree. The loader does not find the HIP adapter on Windows, hence the
`UR_ADAPTERS_FORCE_LOAD` list that `env.py` builds.

## sushiruntime/services/diag.py

Read-only troubleshooting. When a build picks the "wrong" compiler or a path looks off,
`sr config` answers what the CLI resolved and where each value came from (default,
`config.toml` or an environment override), and `sr env` answers which environment cmake and
ctest run under. Both are `sushicore.diag.Diagnostics`. What this file supplies is
SushiRuntime's own: the sanitizer build tree, which no other module in the stack has, and
which is why `sr env` takes a flag the others do not.

## sushiruntime/services/discovery.py

The walk over the build tree is shared; see `sushicore.discovery.ExecutableIndex`. This module
contributes only which directories to prune, and it does not spell them out either. They are
the sibling checkouts `PROFILE` already names, because a module that builds a dependency
in-tree must not offer that dependency's executables as its own.

`sr run --pick` offers the built examples, each with its description, and `--all` offers every
program; `--sort` is its hidden alias, announced through `ALIASES.flag_announcer`. `project.run` passes `ExampleCatalog.in_project(root)` to the shared
`resolve`, which does the choosing; this module adds nothing to it.

## sushiruntime/services/packaging.py

Packaging is the release action: install to a prefix, then archive that prefix. It does not
check whether the result works. That question has a pass or fail answer and so belongs with
the tests, as `sr test --label package`, which installs to the build tree's own stage
directory and then builds and runs a consumer against it with nothing else on `PATH`.

## sushiruntime/services/project.py

### The trees

Each build type has its own tree, `build/default-<type>`: `default-debug`, `default-release` and
`default-relwithdebinfo`. The type picks the tree, so switching type recompiles nothing, and the
configure stamp does not hold the type. A configure that would give a tree another type than the
one cached in it is refused by `sushicore.tree_guard.refuse_unfit_tree`. Debug is the
default for `build`, `test`, `run`, `package` and `env`; `bench` defaults to Release. `--type`
picks another tree, and `--build-dir` names a tree outright.

`--distributed` is part of the tree's name: `build/distributed-<type>`, and
`build/asan-distributed-release` beside a sanitizer. `build`, `test`, `run`, `bench`, `package` and
`clean` take it. A command without it works in the plain tree with the layer off. A `default-<type>`
tree configured with the layer on is refused until `sr clean --type <type> --yes` removes it.

Every configure passes the compile and link launchers of the memory gate
(`sushicore.build_admission.launcher_defines`), through ccache when `ccache_exe` or `PATH` has it.
The compile gets `--parallel` with the hardware threads unless `--jobs` is given, and a stop
file in `build/build_gate/` makes the build refuse to start. `sr build --report` prints the time
and the peak memory of each kind of build edge, and writes `build_report.json` into the tree.

### The ASan tree

AddressSanitizer builds go to an isolated `build/asan-release` tree, kept apart from the CUDA
trees so that neither clobbers the other. ASan forces CUDA off, because the CUDA Unified Runtime
adapter's `urVirtualMemReserve` collides with the virtual address range ASan reserves. The
tree stays a Release build and never sets `SR_THREAD_SANITIZER`; TSan and ASan cannot coexist. For the same reason `sr run --asan`
pins the run to the OpenCL CPU device, so the SYCL runtime never loads the CUDA adapter.

On Linux the tree carries UndefinedBehaviorSanitizer as well, with
`-fno-sanitize-recover=undefined`, so undefined behaviour stops the test that hit it.

With the oneapi toolchain the ASan tree takes acpp, or else the intel/llvm bundle's clang++,
when either is installed. A clang++ found only on `PATH` is passed over, since a system clang
has no SYCL; with neither, icpx builds the tree, and each sanitizer flag reaches its host pass only, through
`-Xarch_host`, as on Windows.

### sanitizer_flags.py

`sushiruntime/toolchains/sanitizer_flags.py` holds the flags, `K_ASAN_FLAGS` for Linux and
`K_ASAN_FLAGS_WINDOWS`, and `host_pass_only()`, which scopes them for icpx. The compiler that builds
decides: `toolchain_of()` maps it to its toolchain, so a substitute for icpx takes its own flags. No
flag is given for C, since the project enables CXX alone.

Windows needs three adjustments the Linux driver does not.

`-Xarch_host`. `-fsycl` compiles a translation unit twice, once for the host and once for
the SPIR-V device, and AddressSanitizer exists only for the host. Passed unqualified, the
Windows driver reports `-Woption-ignored` for the device pass, and the tree's `-Werror` turns
that into a failure on the first source file. Scoping the flag to the host pass leaves no
diagnostic to suppress. Suppressing it would not have worked anyway, since the target-level
`-Werror` lands after `CMAKE_CXX_FLAGS` on the command line and promotes everything again.

`_DISABLE_STL_ANNOTATION`. MSVC's STL links `stl_asan.lib` for its container annotations, and
that library ships with the Visual Studio "C++ AddressSanitizer" component, not with the
compiler, so a stock Build Tools install does not have it. Turning the annotations off keeps
the lane buildable there. The cost is container-overflow detection inside the annotated
containers; heap overflow, stack overflow, use-after-free and double-free reporting are
unaffected.

The umbrella macro is used, not the per-container ones. Naming the containers one by one
(`_DISABLE_STRING_ANNOTATION`, `_DISABLE_VECTOR_ANNOTATION`) went stale the moment MSVC's STL
learned to annotate one more: 14.51 added `std::optional`, whose annotation kept emitting the
`stl_asan.lib` autolink and broke the link with `could not open 'stl_asan.lib'`.
`_DISABLE_STL_ANNOTATION` is the documented switch that covers all of them (see
`__msvc_sanitizer_annotate_container.hpp`) and will cover whatever is added next.

`-fsanitize-address-use-after-return=never`. ASan's use-after-return detection moves locals
into a heap-allocated "fake stack", and on the MSVC ABI that code generation produces EH state
tables the CRT unwinder cannot read. Any throw issued from inside a catch handler, a bare
`throw;` rethrow or a fresh throw alike, then faults in `__FrameHandler3::GetUnwindTryBlock` on
a null read before it reaches any handler. The fault was reduced to a 20-line program with no
SushiRuntime code in it, so the cause is the toolchain, not the tree. The same program is
correct at `-O0` for a rethrow and still dies for a throw-copy, which is why the flag is the
fix and lowering the optimisation level is not.

The setting costs nothing here. The fake stack is what the flag removes, and its reporting is
off unless `ASAN_OPTIONS` carries `detect_stack_use_after_return=1`, which this CLI has never
set (`_inject_sanitizer_options` in `env.py` handles `LSAN_OPTIONS` only). Heap overflow,
use-after-free, double-free and global overflow reporting are all unaffected; this was
verified against a deliberate heap-buffer-overflow with the flag on.

These adjustments are Windows only. The Itanium ABI unwinder Linux uses is not affected, and
`K_ASAN_FLAGS` keeps full use-after-return instrumentation there.

### ASAN_BENCHMARKS

The benchmark binary installs a global `operator new` and `operator delete` replacement to
count allocations (`tests/surface/api/graph/benchmark_dynamic_graph.cpp`), which is the
same thing AddressSanitizer replaces. On Windows the two collide as a duplicate-symbol link
error. Excluding the suite is right in any case: ASan's redzones and quarantine make its
timings and allocation counts meaningless, so an ASan benchmark run would report numbers
nobody should read. The sanitizer lane exists for correctness; the benchmark lane runs
uninstrumented. A ThreadSanitizer build on Linux leaves the suite out for the same reason: the
TSan runtime defines `operator new` too, and the link fails on the duplicate.

### Suites

The fine-grained suites are CTest labels, assigned in `tests/CMakeLists.txt` from the GTest
suite-name prefix convention. Each suite maps to a label-selection regex for `ctest -L`. A
single category anchors an exact match. The two umbrellas, functional and benchmark, are an
alternation over their sub-labels and not a label of their own, because a baked-in umbrella
label does not survive `gtest_discover_tests` on current CMake (see `tests/CMakeLists.txt`).
`all` selects everything and passes no `-L`.

### Configure

A build tree with no stamp, from before the stamp existed or from a hand-run cmake, is
reconfigured once so that the tree is known to match the requested configuration.

A build never removes a tree. A tree configured with another generator, or for another source
folder, is refused with a message that names `sr clean`, because CMake cannot change either in place;
any other difference is configured in place.

GPU backend selection is delegated to CMake, `cmake/gpu/DetectGpu.cmake`, on every platform. It
resolves the vendor: nvidia to cuda, amd to rocm, intel, or cpu. "auto" detects which vendors
have both a toolkit and hardware and targets them. Where nothing answers it builds the
portable CPU/OpenCL path, so a missing CUDA toolkit does not hard-fail with "cannot find
libdevice". "cpu" forces that path, and ASan selects it. DetectGpu is the single
source of truth; the CLI does not probe nvcc itself.

Windows is not pinned to "cpu". The host compiles `-fsycl-targets=spir64,nvidia_gpu_sm_89`
with the bundled intel/llvm and the installed CUDA toolkit, and `hub install` offers that
toolkit as a component. A pin would provision a toolkit the build could never use, and would
make the two CLIs of a workspace disagree about one machine, since SushiEngine passes no
backend and gets "auto". Detection is one question with one answer, asked in one place.

On Windows the compiler is toolchain-specific: intel-llvm and sushisycl use clang++, oneapi uses
icx-cl, adaptivecpp uses acpp. `-DSR_SYCL_TOOLCHAIN` is passed explicitly so that `CMakeLists.txt`
does not force it from the compiler name (icx-cl implying oneapi, for example), which would
diverge from the environment the CLI snapshots.

`CMAKE_CXX_FLAGS` holds `BASE_CXX_FLAGS`, which is empty, and the ASan flags of an ASan build.
It carries no `-fsycl`: `sushiruntime_apply_sycl()` gives the device pass to the units that
instantiate a kernel, as the toolchain's file in `cmake/sycl/` says, and AdaptiveCpp and SushiSYCL
inject their own flags through `add_sycl_to_target`. The entry is passed on every configure, and `BASE_CXX_FLAGS` is part of
the configure stamp, so a tree configured with other flags there is configured again.

### Test and run environment

`ctest` spawns the test binaries, so it hits the same run-time Unified Runtime mismatch as
`sr run`, and both neutralize setvars' `LD_LIBRARY_PATH` for the oneAPI build. Both also clear
an inherited `CUDA_LAUNCH_BLOCKING`: a stray `CUDA_LAUNCH_BLOCKING=1` serializes every kernel
and silently breaks the async overlap tests.

## sushiruntime/services/library_packages.py

`sr` links SushiLog as a built package and never compiles it. Before the configure,
`build` asks `cfg.sushi_packages` for the packages of its closure, with the compiler the build
uses, and passes `-D<Package>_DIR` for each to CMake; no `-D<NAME>_DIR` reaches CMake for a
packaged library. The packages take the build type sushicore's `package_build_type`
names: release for every type but `relwithdebinfo`. The runtime passes no option to a library.

The run-time folders of the packages go first on `PATH` (Windows) or `LD_LIBRARY_PATH` (Linux)
for the build, and `build` records them in `.sushiruntime_package_dirs.json` in the tree, so
`test`, `bench` and `run` put the same folders on the path without resolving again.

Each package reaches CMake through a folder of the runtime's own, which sushicore's package mirror keeps as a copy of the chosen package: a file whose bytes did not change keeps its
time, so a new digest compiles again only what includes a changed header, and the tree is never
cleaned for it.

`build --build-dir <path> --lean` and `package --build-dir <path>` are the contract a consumer's
package build runs. `--lean` builds no tests, examples or benchmarks. `SUSHISTACK_CXX` names the
compiler that outranks the configured one, on both platforms.

## sushiruntime/services/select.py

When the chosen toolchain is not installed, `sr toolchain` names the exact profile to install, or the
setting that names an installed SushiSYCL. That message is what the user asked the command for.

## sushiruntime/services/surroundings.py

`build`, `test`, `bench`, `run`, `clean`, `docs`, `package` and the `container` services take an
optional `surroundings` argument: the console they print through, the runner that spawns their
commands, the checkout, the configuration, the provisioner of library packages and the function
that captures a command's output. Every part defaults to what the command used before the
argument existed, so `sr` behaves as it did. A caller of the Typer app hands the same object in
as the app's context object (`CliRunner().invoke(app, args, obj=surroundings)`); a command
reads it and passes it on, and no flag or output changes. The tests build it from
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

The tests pin what `docker.build` and `docker.run` hand to it: the argv for every flag
combination, and that the interactive `docker run -it` invocation still lets `Runner.run`
inherit this process's stdio exactly as `subprocess.run(cmd, cwd=str(cwd))` did.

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

## tests/test_toolchain_sanitizers.py

The tests hold what an AddressSanitizer build and a Linux environment ask of the classes in
`sushiruntime/toolchains/`: the flags of the compiler that builds, the compilers taken in place of icpx,
and the script that is sourced for the selected toolchain alone.

## tests/test_toolchain_selection.py

Switching the SYCL toolchain has to switch it, from both directions. Two independent defects
made `sr toolchain <name>` a no-op, and neither said anything.

CMake's side inferred the toolchain from the compiler's file name under a guard that claimed
to check "the caller left the default" but only checked that a compiler had been pinned. An
explicit `-DSR_SYCL_TOOLCHAIN` was overwritten, and the build configured for a toolchain nobody
asked for.

The CLI's side keyed its configure stamp on the build type, distribution, GPU backend and test
flag, but not on the toolchain. So `sr build`, `sr toolchain adaptivecpp`, `sr build` matched
the old stamp, skipped configure and reused the previous tree. The cache in that tree still
read the old toolchain, so nothing anywhere disagreed.

Both halves had to be fixed for the command to work, which is why both are pinned.

SushiSYCL's host compiler is a clang++, the name the inference reads as intel-llvm, so one test holds
that stating `sushisycl` with a clang++ draws no mismatch warning. The last tests run
`sushiruntime_sushisycl_targets()` of `cmake/sycl/SushiSycl.cmake` over the triples the GPU backends
declare: `spir64` is the CPU of the clang toolchains and `host` is SushiSYCL's, so leaving `spir64` in
would compile every kernel once more for an Intel GPU nobody asked for.

## tests/test_sycl_toolchains.py

The tests hold what each toolchain's file in `cmake/sycl/` gives the build. They configure a project of
three programs that enables no language, with a compiler that is a path and packages that record how
their commands were called, so the four toolchains run on every machine. SushiCore's SYCL module is the
installed one, so a function it renames or takes away fails here and not in the next build. CMake refuses to generate a
program without a language after the configure, so the tests read what the project reported and not
the exit code.

One test asks every file for the whole contract of `sycl/Toolchains.cmake`, since a missing answer
would fail on that toolchain alone. The package tests configure a second project with the two files an
install writes, as a consumer would. `SR_NVCC` is preset, so the options carry no CUDA folder of the
machine.

## tests/test_sushisycl_toolchain.py

The tests hold what `sr` hands over for SushiSYCL: the `SushiSYCL_DIR` of a named and of a provisioned
package, the package's `bin` in front of `PATH`, and that a package without a clang++ is not an
installed toolchain.

## tests/test_rocm_route.py

The ROCm route is all or nothing. The tests guard against a build that hands CMake a route with
a piece missing, such as device libraries and no adapter, which would configure for AMD offload
and fail at compile or at run. They also pin the quoted, comma separated adapter list the loader
takes, and that only a tree whose cache resolved `rocm` is treated as offloading to it.
