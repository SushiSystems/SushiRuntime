# cli.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""SushiRuntime developer CLI (`sr`).

Thin Typer layer: commands only parse arguments and delegate to the service
layer in ``sushiruntime.services``.
"""

from __future__ import annotations

from pathlib import Path
from typing import Callable, NamedTuple, Optional, Sequence

import typer
from sushicore import entry
from sushicore.build_purpose import Purpose, runs_on_option
from sushicore.clean_command import ToolchainTrees, register_clean_command
from sushicore.command_surface import (K_KEEP_GOING_HELP, register_devices_command,
                                       register_records_commands)
from sushicore.command_surface.toolchain_command import register_toolchain_command
from sushicore.diag_commands import register_diagnostic_commands
from sushicore.docs_bundle import ApiSource, register_docs_commands
from sushicore.machine_device_chooser import machine_device_chooser
from sushicore.provision.commands import ModuleProvision, register_provision_commands
from sushicore.provision.toolchains.registry import DEFAULT_REGISTRY
from sushicore.root_options import register_root_options
from sushicore.testing import filter_option
from sushicore.toolchain_chooser import ToolchainChooser
from sushicore.typer_help import help_group

from . import console
from .aliases import ALIASES
from .config import PROFILE, config_dir, find_project_root, load_config
from .services import api_docs as api_docs_svc
from .services import bench as bench_svc
from .services import build as build_svc
from .services import diag as diag_svc
from .services import docker as docker_svc
from .services import packaging as packaging_svc
from .services import run as run_svc
from .services import testing as testing_svc
from .services.build_trees import (
    K_BENCH_TYPE, K_DEFAULT_TREE, K_DEFAULT_TYPE, K_PACKAGE_TYPE, K_PURPOSE_SWITCH,
    K_TREE_VARIANTS, BuildType, build_tree)
from .services.surroundings import Surroundings
from .services.testing import Label

K_DISTRIBUTION = "sushiruntime-cli"
K_TOOLCHAIN = "Toolchain"
K_PROJECT = "Project"
K_DIAGNOSTICS = "Diagnostics"
K_CONTAINER = "Container"
K_API_XML = "build/docs/api-site/xml"

_help_group = help_group(console.current)

app = typer.Typer(
    name="sr",
    cls=_help_group,
    help="SushiRuntime developer CLI — build, test, run, and container management.",
    no_args_is_help=True,
    add_completion=False,
    rich_markup_mode="rich",
)

register_root_options(app, distribution=K_DISTRIBUTION)


def _surroundings(ctx: typer.Context) -> Surroundings | None:
    """Returns the surroundings the caller of the app handed in as its object, else None."""
    return ctx.obj if isinstance(ctx.obj, Surroundings) else None


def _tree_type(name: BuildType, asan: bool) -> BuildType:
    """Returns the sanitizer build type when `--asan` is given, else *name*."""
    return BuildType.asan if asan else name


def _tree_option(default: BuildType, what: str) -> BuildType:
    """Returns the `--type` option of a command that finds the tree of a build type."""
    return typer.Option(
        default, "--type", case_sensitive=False,
        help=f"Build type of the tree {what}. Each type has its own tree under build/.")


def _group(help_text: str) -> typer.Typer:
    """Returns a sub-application that draws the shared help page under *help_text*."""
    return typer.Typer(
        cls=_help_group,
        help=help_text,
        no_args_is_help=True,
        rich_markup_mode="rich",
    )


container_app = _group("Build and run the development container.")
app.add_typer(container_app, name="container", rich_help_panel=K_CONTAINER)

docker_alias_app = _group("The old spelling of `sr container`.")
app.add_typer(docker_alias_app, name="docker", hidden=True)


register_toolchain_command(
    app,
    ToolchainChooser(program=PROFILE.program, console=console, load_config=load_config,
                     find_root=find_project_root, config_dir=config_dir),
    program=PROFILE.program, names=DEFAULT_REGISTRY.names(), panel=K_TOOLCHAIN)

register_devices_command(
    app, machine_device_chooser(PROFILE.program, console, settings=load_config),
    program=PROFILE.program, panel=K_TOOLCHAIN)


@app.command(
    "build",
    rich_help_panel=K_PROJECT,
    epilog="sr build\n"
           "sr build --type release  # The Release tree, build/default-release\n"
           "sr build --jobs 8  # Compile with eight parallel jobs\n"
           "sr build --keep-going  # Show the errors of independent sources in one run\n"
           "sr build --report  # Time and memory per kind of build edge\n"
           "sr build --distributed --no-test\n"
           "sr build --type release --runs-on any-machine  # The tree `sr package` archives\n"
           "sr build --build-dir build/pkg-x --lean  # What a consumer's package build runs",
)
def build(
    ctx: typer.Context,
    type: BuildType = typer.Option(
        K_DEFAULT_TYPE, "--type", "-t", case_sensitive=False,
        help="Build type; each type has its own tree under build/. "
             "'asan' uses an isolated build/asan-release tree (CUDA off); 'tsan' builds "
             "ThreadSanitizer into build/tsan-relwithdebinfo."),
    distributed: bool = typer.Option(
        False, "--distributed",
        help="Build the master-worker distributed layer, in a tree of its own: "
             "build/distributed-<type>."),
    runs_on: Optional[Purpose] = runs_on_option("build"),
    force: bool = typer.Option(
        False, "--force",
        help="On Linux, fall back to clang++/clang when the selected toolchain's compiler "
             "is missing, instead of stopping."),
    no_test: bool = typer.Option(
        False, "--no-test",
        help="Skip compiling the test suite (SR_BUILD_TESTS=OFF). Tests are built by default."),
    jobs: Optional[int] = typer.Option(
        None, "--jobs", "-j", min=1,
        help="Parallel compile jobs. When omitted, the build_jobs config key, else the hardware "
             "threads (CMAKE_BUILD_PARALLEL_LEVEL when it is set)."),
    keep_going: bool = typer.Option(False, "--keep-going", help=K_KEEP_GOING_HELP),
    build_dir: Optional[str] = typer.Option(
        None, "--build-dir", metavar="PATH",
        help="Build in this tree, below the checkout, instead of the tree of the build type."),
    lean: bool = typer.Option(
        False, "--lean",
        help="Build no tests, examples or benchmarks; what a package build of the runtime uses."),
    report: bool = typer.Option(
        False, "--report",
        help="Print the time and the peak memory of each kind of build edge, and the lowest "
             "free memory. Writes build_report.json into the tree."),
):
    """Configure and build the project."""
    raise typer.Exit(build_svc.build(type, distributed, force,
                                     tests=not no_test, jobs=jobs, keep_going=keep_going,
                                     lean=lean,
                                     build_dir=build_dir, report=report,
                                     surroundings=_surroundings(ctx), runs_on=runs_on))


@app.command(
    "test",
    rich_help_panel=K_PROJECT,
    epilog="sr test  # Every size, without the quarantined tests\n"
           "sr test --label small\n"
           "sr test --module scheduler  # The tests of one module\n"
           "sr test --filter 'Small_OffloadGate.*'  # The cases a GoogleTest filter names\n"
           "sr test --repeat 5  # Hunt a flaky test",
)
def test(
    ctx: typer.Context,
    label: Optional[Label] = typer.Option(
        None, "--label", "-l", case_sensitive=False,
        help="Run one size (small, medium, large), the quarantined tests or the package check."),
    distributed: bool = typer.Option(
        False, "--distributed", help="Run the tests of the tree built with --distributed."),
    runs_on: Optional[Purpose] = runs_on_option("test"),
    filter: Optional[str] = filter_option(),
    module: Optional[str] = typer.Option(
        None, "--module", "-m",
        help="Run the tests of one module (its folder name); replaces --label."),
    type: BuildType = _tree_option(K_DEFAULT_TYPE, "the tests run from"),
    asan: bool = typer.Option(
        False, "--asan", help="Run the build/asan-release tree; the same as --type asan."),
    repeat: int = typer.Option(
        0, "--repeat", "-r", min=0,
        help="Re-run each test up to N times, stopping on the first failure "
             "(ctest --repeat until-fail). Handy for hunting flaky tests."),
    jobs: Optional[int] = typer.Option(
        None, "--jobs", "-j", min=1,
        help="Tests run at once. When omitted, the build_jobs config key, else the hardware "
             "threads less four, lowered to fit the free memory."),
    build_dir: Optional[str] = typer.Option(
        None, "--build-dir", metavar="PATH",
        help="Run the tests of this tree, below the checkout, instead of the tree of the build "
             "type."),
):
    """Run the tests through the shared test command, which shuffles them and judges their times.

    For other GTest knobs (break-on-failure) run the binary directly:
    sr run sr_surface_tests -- --gtest_break_on_failure
    """
    raise typer.Exit(testing_svc.test(
        label, distributed, filter, _tree_type(type, asan), repeat, module, jobs, build_dir,
        surroundings=_surroundings(ctx), runs_on=runs_on))


@app.command(
    "bench",
    rich_help_panel=K_PROJECT,
    epilog="sr bench\n"
           "sr bench --filter 'Stress_*'  # --gtest_filter for every program\n"
           "sr bench graph_runtimes -- --workload chain  # The comparison; options after --\n"
           "sr bench graph_runtimes --contenders  # Also raw CUDA, Taskflow and Kokkos\n"
           "sr bench cluster_transfer --distributed  # Transfers to one worker; see its README",
    context_settings={"allow_extra_args": True, "ignore_unknown_options": True},
)
def bench(
    ctx: typer.Context,
    scenario: Optional[str] = typer.Argument(
        None, help="A scenario benchmark of applications/benchmarks, such as graph_runtimes."),
    contenders: bool = typer.Option(
        False, "--contenders",
        help="With graph_runtimes, also build and run its raw CUDA, Taskflow and Kokkos programs."),
    distributed: bool = typer.Option(
        False, "--distributed", help="Run the benchmarks of the tree built with --distributed."),
    runs_on: Optional[Purpose] = runs_on_option("bench"),
    filter: Optional[str] = typer.Option(
        None, "--filter", "-f", help="--gtest_filter passed to every benchmark program."),
    type: BuildType = _tree_option(K_BENCH_TYPE, "the benchmarks run from"),
):
    """Run every benchmark program the build produced, or one scenario benchmark."""
    if scenario is None and contenders:
        raise typer.BadParameter("--contenders runs with a scenario: sr bench graph_runtimes "
                                 "--contenders")
    if scenario is not None:
        raise typer.Exit(bench_svc.bench_scenario(scenario, contenders, list(ctx.args), type,
                                                  _surroundings(ctx), distributed, runs_on))
    raise typer.Exit(bench_svc.bench(distributed, filter, type, _surroundings(ctx), runs_on))


@app.command(
    "run",
    rich_help_panel=K_PROJECT,
    epilog="sr run sr_api_benchmarks  # Exact name, then substring match\n"
           "sr run --pick  # Pick an example interactively\n"
           "sr run --pick --all  # Pick from every program, tests and benchmarks included\n"
           "sr run sr_api_benchmarks -- --gtest_filter='Performance_*'  # Arguments after -- go to it",
    context_settings={"allow_extra_args": True, "ignore_unknown_options": True},
)
def run(
    ctx: typer.Context,
    target: Optional[str] = typer.Argument(
        None, help="Executable name to run (exact, then substring match)."),
    pick: bool = typer.Option(
        False, "--pick", help="Interactively pick an example."),
    sort: bool = typer.Option(
        False, "--sort", hidden=True, callback=ALIASES.flag_announcer("sr run --sort"),
        help="The old spelling of --pick."),
    list_all: bool = typer.Option(
        False, "--all",
        help="With --pick, also list the test and benchmark programs."),
    distributed: bool = typer.Option(
        False, "--distributed", help="Run from the tree built with --distributed."),
    runs_on: Optional[Purpose] = runs_on_option("run"),
    type: BuildType = _tree_option(K_DEFAULT_TYPE, "the executable is run from"),
    asan: bool = typer.Option(
        False, "--asan",
        help="Run binaries from the build/asan-release tree; the same as --type asan."),
):
    """Run a built executable. Args after `--` are forwarded to it."""
    raise typer.Exit(
        run_svc.run(target=target, sort=pick or sort, distributed=distributed,
                    build_type=_tree_type(type, asan), app_args=list(ctx.args),
                    list_all=list_all, surroundings=_surroundings(ctx), runs_on=runs_on)
    )


@app.command(
    "package",
    rich_help_panel=K_PROJECT,
    epilog="sr package\n"
           "sr package --prefix build/dist --no-archive  # Install only, no CPack\n"
           "sr package --build-dir build/pkg-x --prefix ../staging --no-archive --force\n"
           "sr package --prefix ../staging --force  # Clear a directory sr did not stage",
)
def package(
    ctx: typer.Context,
    build_dir: Optional[str] = typer.Option(
        None, "--build-dir", metavar="PATH",
        help="The built tree to install from, below the checkout. Defaults to the tree of --type."),
    type: BuildType = _tree_option(K_PACKAGE_TYPE, "that is installed"),
    distributed: bool = typer.Option(
        False, "--distributed", help="Install from the tree built with --distributed."),
    runs_on: Optional[Purpose] = runs_on_option("package"),
    prefix: Optional[str] = typer.Option(
        None, "--prefix",
        help="Where to install; the directory is emptied first. Defaults to build/dist."),
    no_archive: bool = typer.Option(
        False, "--no-archive", help="Install only; do not run CPack."),
    force: bool = typer.Option(
        False, "--force",
        help="Clear a --prefix that holds files this command did not stage."),
):
    """Install the built tree to a prefix and archive it for redistribution.

    This produces the artifact; it does not check it. `sr test --label package`
    is the check — it builds tests/package/ against an installed prefix and runs
    it with nothing on PATH but the prefix, which is what catches a package that
    only works because this machine already has the SYCL runtime installed.
    """
    raise typer.Exit(
        packaging_svc.package(prefix=prefix, archive=not no_archive, force=force,
                              build_dir=build_dir, build_type=type,
                              surroundings=_surroundings(ctx), distributed=distributed,
                              runs_on=runs_on))


register_clean_command(
    app, lambda ctx: _surroundings(ctx) or Surroundings(), program="sr", panel=K_PROJECT,
    names={None: K_DEFAULT_TREE}, variants=K_TREE_VARIANTS,
    build_types=[BuildType.debug.value, BuildType.release.value, BuildType.relwithdebinfo.value],
    type_trees={build_type.value: build_tree(Path(), build_type).name
                for build_type in (BuildType.asan, BuildType.tsan)},
    toolchains=ToolchainTrees(DEFAULT_REGISTRY.names(), lambda target: target.cfg.toolchain))


def _api_source(root: Path | None = None) -> ApiSource:
    """Returns how `sr` builds the API reference and where Doxygen leaves its XML.

    Args:
        root: The checkout the XML lies below; the one the working folder sits in when None.
    """
    return ApiSource(build=api_docs_svc.docs, xml_dir=(root or find_project_root()) / K_API_XML)


def _docs_alias() -> None:
    """Builds the API reference; the callback behind the old spelling `sr doxygen`."""
    raise typer.Exit(api_docs_svc.docs())


register_docs_commands(
    app,
    program=PROFILE.program,
    panel=K_PROJECT,
    project_root=find_project_root,
    api=_api_source,
    report=lambda line: console.success(line),
    group_cls=_help_group,
)

register_records_commands(
    app,
    program=PROFILE.program,
    project_root=find_project_root,
    report=lambda line: console.success(line),
    group_cls=_help_group,
)


@container_app.command(
    "build",
    epilog="sr container build\n"
           "sr container build --no-cache --oneapi  # Every layer again, with icpx",
)
def container_build(
    ctx: typer.Context,
    no_cache: bool = typer.Option(
        False, "--no-cache",
        help="Rebuild every layer from scratch (ignore Docker's cache)."),
    oneapi: bool = typer.Option(
        False, "--oneapi",
        help="Also install the Intel oneAPI DPC++ compiler (icpx) in the image "
             "(several GB; needed only for the 'oneapi' toolchain)."),
):
    """Build the sushiruntime Docker image."""
    raise typer.Exit(docker_svc.build(no_cache=no_cache, oneapi=oneapi,
                                      surroundings=_surroundings(ctx)))


@container_app.command(
    "run",
    epilog="sr container run\n"
           "sr container run --no-gpu  # Headless or CI machines\n"
           "sr container run --admin  # Privileged, for profiling",
)
def container_run(
    ctx: typer.Context,
    admin: bool = typer.Option(
        False, "--admin",
        help="Run with --privileged --cap-add=SYS_ADMIN (for profiling)."),
    no_gpu: bool = typer.Option(
        False, "--no-gpu",
        help="Omit --gpus all (useful when CUDA is disabled or no GPU is available)."),
):
    """Start the developer container with the repo mounted."""
    raise typer.Exit(docker_svc.run(admin=admin, no_gpu=no_gpu,
                                    surroundings=_surroundings(ctx)))


class _AliasRow(NamedTuple):
    """Holds where an old spelling answers, its word there, and the command it runs."""

    parent: typer.Typer
    word: str
    callback: Callable[..., None]
    old: str


_ALIAS_ROWS: tuple[_AliasRow, ...] = (
    _AliasRow(app, "doxygen", _docs_alias, "sr doxygen"),
    _AliasRow(docker_alias_app, "build", container_build, "sr docker build"),
    _AliasRow(docker_alias_app, "run", container_run, "sr docker run"),
)

for _row in _ALIAS_ROWS:
    ALIASES.command(_row.parent, _row.word, _row.callback, _row.old, hidden=_row.parent is app)


register_diagnostic_commands(
    app, diag_svc.DIAGNOSTICS, program=PROFILE.program, panel=K_DIAGNOSTICS, env=False)


@app.command(
    "env",
    rich_help_panel=K_DIAGNOSTICS,
    epilog="sr env\n"
           "sr env --all  # Every variable, not just the build-relevant ones\n"
           "sr env --type release  # The Release tree's environment\n"
           "sr env --asan  # The build/asan-release tree's environment",
)
def env(
    all: bool = typer.Option(
        False, "--all", "-a", help="Show every variable, not just build-relevant ones."),
    type: BuildType = _tree_option(K_DEFAULT_TYPE, "whose environment is printed"),
    asan: bool = typer.Option(
        False, "--asan", help="Inspect the build/asan-release tree's environment."),
):
    """Print the environment cmake/ctest/run subprocesses execute under."""
    raise typer.Exit(diag_svc.env_dump(show_all=all, build_type=_tree_type(type, asan)))


register_provision_commands(app, ModuleProvision(
    profile=PROFILE,
    project_root=find_project_root,
    load_config=load_config,
    console=lambda: console,
    panel=K_DIAGNOSTICS,
    uses_base=True,
    devices_command=f"{PROFILE.program} devices",
    purpose_switch=K_PURPOSE_SWITCH,
))


def _print_error(message: str) -> None:
    """Prints one error line through the CLI's console."""
    console.error(message)


def main(argv: Sequence[str] | None = None,
         report: Callable[[str], None] = _print_error) -> None:
    """Runs `sr`, turning a failure the user can act on into one line and exit code 1.

    Args:
        argv: The arguments to parse; the process's own when None.
        report: Prints the one error line; the CLI's console by default.
    """
    entry.run(app, report, argv=argv)


if __name__ == "__main__":
    main()
