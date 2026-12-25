# run_environment.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Builds the environment a program of a build tree runs under.

See cli/README.md.
"""

from __future__ import annotations

import os
from pathlib import Path

from ..config import Config
from ..env import load_build_env
from . import library_packages


def neutralize_runtime_ld(cfg: Config, root: Path, env: dict[str, str]) -> None:
    """Strip the LD_LIBRARY_PATH of the toolchain's script from a *run-time* env.

    A oneAPI binary needs setvars at BUILD time, but not at RUN time: its
    build-tree RPATH already resolves the exact oneAPI libs it linked. Letting
    setvars' LD_LIBRARY_PATH ride along prepends a second libur_loader/umf/tcm
    set ahead of them, which mismatches the CUDA UR adapter and segfaults in
    SYCL device discovery (urVirtualMemMap). Restore the parent shell's known-
    good path instead of dropping it outright, so libcuda under nvidia/lib64
    stays reachable.
    """
    if cfg.sycl_toolchain().environment_script(cfg.toolchain_search(root)) is None:
        return
    shell_ld = os.environ.get("LD_LIBRARY_PATH")
    if shell_ld is not None:
        env["LD_LIBRARY_PATH"] = shell_ld
    else:
        env.pop("LD_LIBRARY_PATH", None)


def run_environment(cfg: Config, root: Path, build_dir: Path) -> dict[str, str]:
    """Return the environment a binary of *build_dir* runs under.

    It is the build environment with the library path repaired, and the run-time
    folders of the library packages the tree linked first on the search path.
    """
    env = load_build_env(cfg, root, build_dir)
    neutralize_runtime_ld(cfg, root, env)
    library_packages.prepend_run_dirs(cfg, env, library_packages.read_run_dirs(build_dir))
    # A CUDA_LAUNCH_BLOCKING=1 of the shell serializes every kernel and breaks the overlap tests.
    env.pop("CUDA_LAUNCH_BLOCKING", None)
    return env
