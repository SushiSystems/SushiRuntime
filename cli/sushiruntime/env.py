# env.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Gives the environment that every cmake and ctest subprocess runs under.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

from sushicore.build_env import StackBuildEnv, prepend_path

from . import console
from .config import PROFILE, Config
from .rocm_route import K_FORCE_LOAD, RocmRoute, tree_offloads_to_rocm

CACHE_NAME = ".sushiruntime_env.json"


def _inject_rocm_runtime(cfg: Config, root: Path, build_dir: Path, env: dict[str, str]) -> None:
    """Let a program of a ROCm-offloading Windows tree find the HIP adapter and runtime.

    The Unified Runtime loader does not discover the HIP adapter on Windows, so it is named in
    ``UR_ADAPTERS_FORCE_LOAD`` beside the CUDA and OpenCL adapters, and the toolkit's ``bin``
    goes on ``PATH`` for ``amdhip64``. Only a tree whose configure resolved ROCm gets this, so
    an ASan tree and a machine without the route run exactly as before.
    """
    if not cfg.is_windows or K_FORCE_LOAD in env or not tree_offloads_to_rocm(build_dir):
        return
    route, bundle = RocmRoute.discover(), cfg.bundled_llvm_root(root)
    if route is None or bundle is None:
        return
    prepend_path(env, "PATH", [str(route.root / "bin")])
    env[K_FORCE_LOAD] = route.force_load_value(bundle / "bin")


def _inject_sanitizer_options(root: Path, env: dict[str, str]) -> None:
    """Point LeakSanitizer at the suppression file of the checkout at *root*, if it has one.

    LeakSanitizer runs as part of AddressSanitizer on Linux and reports at process
    exit, so a third-party library that leaks its one-time initialisation makes
    every ASan test process exit non-zero — the tests themselves pass and then the
    binary fails, which reads as a broken suite rather than a known upstream leak.
    Pointing LSan at the checked-in suppression list keeps real leaks failing while
    the known ones stay quiet. Set unconditionally: a non-ASan build never reads
    the variable, and LeakSanitizer does not exist on Windows at all.
    """
    if "LSAN_OPTIONS" in env:
        return  # a caller who set it explicitly outranks us
    suppressions = root / ".config" / "sanitizers" / "lsan_suppressions.txt"
    if suppressions.is_file():
        env["LSAN_OPTIONS"] = f"suppressions={suppressions.as_posix()}"


def load_build_env(cfg: Config, root: Path, build_dir: Path) -> dict[str, str]:
    """Return the environment for build/test/run subprocesses of the checkout at *root*.

    sushicore supplies the toolchain's part: its script or vcvars, read once per tree, and the
    folders of its programs and libraries. The steps after it are this module's own.
    """
    env = StackBuildEnv(profile=PROFILE, console=console, find_root=lambda: root,
                        cache_name=CACHE_NAME).load(cfg, build_dir)
    _inject_rocm_runtime(cfg, root, build_dir, env)
    _inject_sanitizer_options(root, env)
    return env
