# build.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Configures and builds the project.

See cli/README.md.
"""

from __future__ import annotations

import os
from pathlib import Path

from sushicore import build_admission, build_report
from sushicore.errors import SushiCoreError
from sushicore.ninja_log import NinjaLogMark, mark_ninja_log
from sushicore.provision.sushi_packages import PackageError, configure_arguments
from sushicore.toolchain_tree import refuse_another_toolchain
from sushicore.tree_guard import VariantClaim, refuse_unfit_tree

from ..env import load_build_env
from ..rocm_route import RocmRoute
from . import library_packages
from .build_trees import (
    K_CMAKE_BUILD_TYPE, K_TREE_VARIANTS, BuildType, build_tree, clean_command,
    thread_sanitizer_applies, tree_features)
from .cmake_arguments import (
    K_ASAN_BENCHMARKS, K_LEAN_ARGUMENTS, K_THREAD_SANITIZER_OPTION, launcher_arguments,
    linux_arguments, windows_arguments)
from .compiler_choice import (
    build_compiler, check_sanitizer_runtime, on_build_path, sanitizer_flags)
from .configure_stamp import K_STAMP_NAME, configure_stamp, stamp_differs
from .surroundings import Surroundings


def build(build_type: BuildType, distributed: bool = False, force: bool = False,
          tests: bool = True, jobs: int | None = None, lean: bool = False,
          build_dir: str | None = None, report: bool = False, rocm: bool = False,
          surroundings: Surroundings | None = None) -> int:
    """Configure and build the project.

    Args:
        jobs: Parallel compile jobs; the hardware threads when None.
        lean: Builds no tests, examples or benchmarks; what a library package is built as.
        build_dir: The tree to build in, below the project root; the tree of the type when None.
        report: Prints what each kind of build edge cost and writes `build_report.json`.
        surroundings: What the build prints through, runs commands with and reads its checkout
            from; the CLI's own when None.
    """
    ws = surroundings or Surroundings()
    console, driver = ws.console, ws.driver
    console.header("Project Build")
    root = ws.root
    cfg = ws.cfg
    asan = build_type == BuildType.asan
    dist = "ON" if distributed else "OFF"
    cmake_build_type = K_CMAKE_BUILD_TYPE[build_type]
    tree = build_tree(root, build_type, build_dir, distributed, cfg.toolchain)
    tests = tests and not lean

    claim = VariantClaim(
        K_TREE_VARIANTS, tree_features(distributed),
        clean_command(build_type, distributed, cfg.toolchain)) if build_dir is None else None
    try:
        refuse_another_toolchain(tree, cfg.toolchain, driver.cached_value)
        refuse_unfit_tree(driver, tree, build_type=cmake_build_type, generator=cfg.generator,
                          source=root, program="sr", variant=claim)
    except SushiCoreError as error:
        console.error(str(error))
        return 1

    if distributed:
        console.info("Distributed master-worker layer: ON")
    if asan:
        console.info(f"AddressSanitizer: ON (isolated {tree.name} tree, CUDA OFF)")
    console.info(f"Tests: {'ON' if tests else 'OFF'}")
    if lean:
        console.info("Lean: no tests, examples or benchmarks")

    # cmake/gpu/DetectGpu selects the GPU backend on every platform; see cli/README.md.
    gpu_backend = "cpu" if asan else "auto"

    if build_type == BuildType.tsan and not thread_sanitizer_applies(cfg.is_windows, build_type):
        console.error("--type tsan: ThreadSanitizer is not built on Windows.")
        return 1
    if thread_sanitizer_applies(cfg.is_windows, build_type):
        console.info(f"ThreadSanitizer: ON (isolated {tree.name} tree)")

    env = load_build_env(cfg, root, tree)

    cxx = build_compiler(ws, cfg, force, env, asan)
    if cxx is None:
        return 1
    asan_flags = sanitizer_flags(cfg, root, cxx) if asan else ""
    compiler = on_build_path(cxx, env)
    try:
        packages = library_packages.resolve(
            cfg, root, build_type.value, compiler, console.info, console.warn,
            provision=ws.provision_packages)
    except PackageError as error:
        console.error(str(error))
        return 1
    run_dirs = packages.run_dirs(cfg.platform)
    library_packages.record_run_dirs(tree, run_dirs)
    library_packages.prepend_run_dirs(cfg, env, run_dirs)

    sushi_definitions = (*configure_arguments(cfg, root, packages),
                         *cfg.sycl_toolchain().definitions(cfg.toolchain_search(root)))
    # The Windows ROCm route, asked for with --rocm, for a build that may offload.
    rocm_route = (RocmRoute.discover()
                  if rocm and cfg.is_windows and gpu_backend == "auto" else None)
    if rocm and rocm_route is None:
        console.warn("--rocm: no ROCm route under the SushiSystems home; building without it.")
    if rocm_route is not None:
        console.info(f"ROCm route: {rocm_route.root}")
    stamp_key = configure_stamp(dist, gpu_backend, tests,
                                cfg.toolchain, compiler, sushi_definitions, lean,
                                rocm_route.fingerprint(os.environ) if rocm_route else "",
                                asan_flags)
    if driver.needs_configure(tree, cfg.generator, root=root) or stamp_differs(tree, stamp_key):
        console.info(f"Configuring CMake... (type={build_type.value}, "
                     f"distributed={dist}, gpu={gpu_backend}, tests={'ON' if tests else 'OFF'})")
        if cfg.is_windows:
            if asan and (rc := check_sanitizer_runtime(console, cfg, root)) != 0:
                return rc
            args = windows_arguments(driver.cmake(cfg), cfg, tree, cmake_build_type,
                                     gpu_backend, dist, asan_flags, tests, cxx,
                                     rocm_route)
        else:
            args = linux_arguments(driver.cmake(cfg), cfg, tree, cmake_build_type,
                                   gpu_backend, dist, asan_flags, tests, cxx)
            # A benchmark replaces operator new, which TSan's runtime defines as well.
            if thread_sanitizer_applies(cfg.is_windows, build_type):
                args += [K_THREAD_SANITIZER_OPTION, f"-DSR_BUILD_BENCHMARKS={K_ASAN_BENCHMARKS}"]
        if lean:
            args += K_LEAN_ARGUMENTS
        # Each package, the SYCL library's too, reaches CMake as <Package>_DIR.
        args += list(sushi_definitions)
        args += launcher_arguments(cfg, tree)
        rc = driver.configure(args, cwd=root, env=env)
        if rc != 0:
            console.error("CMake configure failed.")
            return rc
        tree.mkdir(parents=True, exist_ok=True)
        (tree / K_STAMP_NAME).write_text(stamp_key)
        library_packages.record_run_dirs(tree, run_dirs)

    console.info("Building...")
    mark = mark_ninja_log(tree)
    rc = driver.compile(cfg, tree, cwd=root, env=env, config=cmake_build_type,
                         jobs=jobs or build_admission.hardware_threads())
    if report:
        _print_report(console, tree, mark)
    if rc == 0:
        console.success("Build completed successfully!")
    else:
        console.error("Build failed.")
    return rc


def _print_report(console, tree: Path, mark: NinjaLogMark) -> None:
    """Print the build that wrote the ninja log of *tree* after *mark*, and write it down."""
    report = build_report.of_build(tree, mark, build_admission.state_dir(tree))
    for line in report.lines():
        console.info(line)
    console.info(f"Report: {report.write(tree)}")
