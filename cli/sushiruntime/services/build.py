# build.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Configures and builds the project.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

from sushicore import build_admission, build_report
from sushicore.build_purpose import Purpose, choose_purpose
from sushicore.devices import KernelTargets
from sushicore.errors import SushiCoreError
from sushicore.job_resolution import resolve_jobs
from sushicore.ninja_log import NinjaLogMark, mark_ninja_log
from sushicore.provision.sushi_packages import PackageSet, configure_arguments
from sushicore.toolchain_tree import refuse_another_toolchain
from sushicore.tree_guard import VariantClaim, refuse_unfit_tree

from ..env import load_build_env
from . import library_packages
from .build_trees import (
    K_CMAKE_BUILD_TYPE, K_TREE_VARIANTS, BuildType, build_tree, clean_command,
    thread_sanitizer_applies, tree_features)
from .cmake_arguments import (
    K_AMD_ARCHITECTURES, ConfigureRequest, configure_command, launcher_arguments)
from .compiler_choice import (
    build_compiler, check_sanitizer_runtime, on_build_path, sanitizer_flags)
from .configure_stamp import K_STAMP_NAME, configure_stamp, stamp_differs
from .surroundings import Surroundings


def build(build_type: BuildType, distributed: bool = False, force: bool = False,
          tests: bool = True, jobs: int | None = None, keep_going: bool = False,
          lean: bool = False,
          build_dir: str | None = None, report: bool = False,
          surroundings: Surroundings | None = None,
          runs_on: Purpose | None = None) -> int:
    """Configure and build the project.

    Args:
        jobs: Parallel compile jobs; the build_jobs key when None, else the hardware threads.
        keep_going: Goes on after an error with every step that does not need the failed one.
        lean: Builds no tests, examples or benchmarks; what a library package is built as.
        build_dir: The tree to build in, below the project root; the tree of the type when None.
        report: Prints what each kind of build edge cost and writes `build_report.json`.
        surroundings: What the build prints through, runs commands with and reads its checkout
            from; the CLI's own when None.
        runs_on: The machines to build for; the settings when None, else this machine.
    """
    ws = surroundings or Surroundings()
    ws.console.header("Project Build")
    purpose = choose_purpose("build", ws.cfg.runs_on, runs_on)
    tree = build_tree(ws.root, build_type, build_dir, distributed, ws.cfg.toolchain, purpose)
    if build_type == BuildType.tsan and not thread_sanitizer_applies(ws.cfg.is_windows, build_type):
        ws.console.error("--type tsan: ThreadSanitizer is not built on Windows.")
        return 1
    try:
        _refuse_tree(ws, tree, build_type, distributed, purpose,
                     names_its_tree=build_dir is not None)
    except SushiCoreError as error:
        ws.console.error(str(error))
        return 1

    asan = build_type == BuildType.asan
    env = load_build_env(ws.cfg, ws.root, tree)
    compiler = build_compiler(ws, ws.cfg, force, env, asan)
    if compiler is None:
        return 1
    request = ConfigureRequest(
        tree=tree, build_type=K_CMAKE_BUILD_TYPE[build_type], compiler=compiler,
        # cmake/gpu/DetectGpu selects the GPU backend on every platform; see cli/README.md.
        gpu_backend="cpu" if asan else "auto",
        distributed=distributed, tests=tests and not lean, lean=lean,
        asan_flags=sanitizer_flags(ws.cfg, ws.root, compiler) if asan else "",
        thread_sanitizer=thread_sanitizer_applies(ws.cfg.is_windows, build_type),
        # What a person has set for the cards of this machine says nothing about other machines.
        amd_architectures=(env.get(K_AMD_ARCHITECTURES, "")
                           if purpose is Purpose.THIS_MACHINE else ""),
        targets=_targets(ws, asan, purpose), purpose=purpose)
    _announce(ws, request, asan)
    try:
        packages = _provide_packages(ws, build_type, tree, compiler, env)
    except SushiCoreError as error:
        ws.console.error(str(error))
        return 1

    return (_configure(ws, request, packages, env)
            or _compile(ws, request, env, _jobs(ws, jobs), keep_going, report))


def _targets(ws: Surroundings, asan: bool, purpose: Purpose) -> KernelTargets:
    """Return the GPUs of this machine the build serves, none for a build that is not for them."""
    if asan or purpose is Purpose.ANY_MACHINE:
        return KernelTargets()
    return ws.cfg.kernel_targets(ws.console.warn)


def _refuse_tree(ws: Surroundings, tree: Path, build_type: BuildType, distributed: bool,
                 purpose: Purpose, names_its_tree: bool) -> None:
    """Refuse a tree CMake cannot turn into the one asked for.

    Args:
        names_its_tree: The caller named the tree, so its name claims no variant.

    Raises:
        SushiCoreError: Another toolchain, build type, generator or source folder has the tree,
            or the memory gate is stopped.
    """
    toolchain = ws.cfg.toolchain
    claim = None if names_its_tree else VariantClaim(
        K_TREE_VARIANTS, tree_features(distributed, purpose),
        clean_command(build_type, distributed, toolchain, purpose))
    refuse_another_toolchain(tree, toolchain, ws.driver.cached_value)
    refuse_unfit_tree(ws.driver, tree, build_type=K_CMAKE_BUILD_TYPE[build_type],
                      generator=ws.cfg.generator, source=ws.root, program="sr", variant=claim)


def _announce(ws: Surroundings, request: ConfigureRequest, asan: bool) -> None:
    """Print what this build turns on or leaves out."""
    console, tree = ws.console, request.tree.name
    if request.distributed:
        console.info("Distributed master-worker layer: ON")
    if request.purpose is Purpose.ANY_MACHINE:
        console.info("Devices: every GPU the toolchain reaches, for machines other than this one")
    if asan:
        console.info(f"AddressSanitizer: ON (isolated {tree} tree, CUDA OFF)")
    if request.thread_sanitizer:
        console.info(f"ThreadSanitizer: ON (isolated {tree} tree)")
    console.info(f"Tests: {'ON' if request.tests else 'OFF'}")
    if request.lean:
        console.info("Lean: no tests, examples or benchmarks")


def _provide_packages(ws: Surroundings, build_type: BuildType, tree: Path, compiler: str,
                      env: dict[str, str]) -> PackageSet:
    """Return the built library packages and put their run-time folders on the path of *env*.

    Raises:
        SushiCoreError: A package cannot be chosen or built.
    """
    packages = library_packages.resolve(
        ws.cfg, ws.root, build_type.value, on_build_path(compiler, env), ws.console.info,
        ws.console.warn, provision=ws.provision_packages)
    run_dirs = packages.run_dirs(ws.cfg.platform)
    library_packages.record_run_dirs(tree, run_dirs)
    library_packages.prepend_run_dirs(ws.cfg, env, run_dirs)
    return packages


def _configure(ws: Surroundings, request: ConfigureRequest, packages: PackageSet,
               env: dict[str, str]) -> int:
    """Configure the tree when it differs from *request*, and return CMake's exit code."""
    cfg, root, tree = ws.cfg, ws.root, request.tree
    # Each package, the SYCL library's too, reaches CMake as <Package>_DIR.
    definitions = (*configure_arguments(cfg, root, packages),
                   *cfg.sycl_toolchain().definitions(cfg.toolchain_search(root)))
    stamp = configure_stamp(cfg.toolchain, request, on_build_path(request.compiler, env),
                            definitions, env)
    if not (ws.driver.needs_configure(tree, cfg.generator, root=root)
            or stamp_differs(tree, stamp)):
        return 0
    ws.console.info(f"Configuring CMake... (type={request.build_type}, "
                    f"gpu={request.gpu_backend})")
    if request.asan_flags and (code := check_sanitizer_runtime(ws.console, cfg, root)) != 0:
        return code
    command = [*configure_command(ws.driver.cmake(cfg), cfg, request), *definitions,
               *launcher_arguments(cfg, tree)]
    code = ws.driver.configure(command, cwd=root, env=env)
    if code != 0:
        ws.console.error("CMake configure failed.")
        return code
    tree.mkdir(parents=True, exist_ok=True)
    (tree / K_STAMP_NAME).write_text(stamp)
    library_packages.record_run_dirs(tree, packages.run_dirs(cfg.platform))
    return 0


def _jobs(ws: Surroundings, explicit: int | None) -> int:
    """Return the compile jobs: *explicit*, else the build_jobs key, else the hardware threads."""
    return resolve_jobs(explicit, ws.cfg.build_jobs, build_admission.hardware_threads)


def _compile(ws: Surroundings, request: ConfigureRequest, env: dict[str, str], jobs: int,
             keep_going: bool, report: bool) -> int:
    """Compile the configured tree and return the exit code."""
    ws.console.info("Building...")
    mark = mark_ninja_log(request.tree)
    code = ws.driver.compile(ws.cfg, request.tree, cwd=ws.root, env=env,
                             config=request.build_type, jobs=jobs, keep_going=keep_going)
    if report:
        _print_report(ws.console, request.tree, mark)
    if code == 0:
        ws.console.success("Build completed successfully!")
    else:
        ws.console.error("Build failed.")
    return code


def _print_report(console, tree: Path, mark: NinjaLogMark) -> None:
    """Print the build that wrote the ninja log of *tree* after *mark*, and write it down."""
    report = build_report.of_build(tree, mark, build_admission.state_dir(tree))
    for line in report.lines():
        console.info(line)
    console.info(f"Report: {report.write(tree)}")
