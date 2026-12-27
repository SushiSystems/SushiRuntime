# run.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Runs one program of a built tree.

See cli/README.md.
"""

from __future__ import annotations

from sushicore.build_purpose import Purpose, choose_purpose
from sushicore.example_catalog import ExampleCatalog

from . import discovery
from .build_trees import K_DEFAULT_TYPE, BuildType, build_command, build_tree
from .run_environment import run_environment
from .surroundings import Surroundings


def run(target: str | None = None, sort: bool = False,
        distributed: bool = False, build_type: BuildType = K_DEFAULT_TYPE,
        app_args: list[str] | None = None, list_all: bool = False,
        surroundings: Surroundings | None = None, runs_on: Purpose | None = None) -> int:
    """Run *target* of the tree of *build_type* with *app_args*, or the program the user picks.

    Args:
        runs_on: The machines the tree was built for; the settings when None, else this machine.
    """
    ws = surroundings or Surroundings()
    console = ws.console
    console.header("Project Run")
    root = ws.root
    cfg = ws.cfg
    purpose = choose_purpose("run", cfg.runs_on, runs_on)
    build_dir = build_tree(root, build_type, distributed=distributed, toolchain=cfg.toolchain,
                           purpose=purpose)
    if not build_dir.is_dir():
        console.error(f"{build_dir.name}/ not found. "
                      f"Run `{build_command(build_type, distributed, purpose)}` first.")
        return 1

    env = run_environment(cfg, root, build_dir)
    # ASan binaries are built CUDA-off, so the run is pinned to the OpenCL CPU device.
    if build_type == BuildType.asan:
        env.setdefault("ONEAPI_DEVICE_SELECTOR", "opencl:cpu")
        env.setdefault("ASAN_OPTIONS", "detect_leaks=0:abort_on_error=1")
        console.info(f"ASan run: device={env['ONEAPI_DEVICE_SELECTOR']}")

    exe = discovery.resolve(build_dir, console, examples=ExampleCatalog.in_project(root),
                            target=target, sort=sort, default=cfg.target_bin, list_all=list_all)
    if exe is None:
        return 1

    console.info(f"Executing: {exe.name}")
    console.console.print(f"[muted]{exe}[/muted]")
    return ws.runner.run([str(exe), *(app_args or [])], root, env)
