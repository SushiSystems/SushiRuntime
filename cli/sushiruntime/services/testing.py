# testing.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Runs the tests of a built tree by size, module or label.

See cli/README.md.
"""

from __future__ import annotations

import enum
import re
from pathlib import Path

from sushicore import cmake_cache
from sushicore.build_purpose import Purpose, choose_purpose
from sushicore.errors import SushiCoreError
from sushicore.sycl_jit_cache import keep_jit_cache
from sushicore.testing import ModuleTests, TestLabel, run_tests, select_labels
from sushicore.testing.labels import K_EVERY_SIZE
from sushicore.testing.program_runner import ProgramRunner
from sushicore.toolchain_tree import refuse_another_toolchain

from ..config import PROFILE
from .build_trees import K_DEFAULT_TYPE, BuildType, build_command, build_tree
from .run_environment import run_environment
from .surroundings import Surroundings


class Label(str, enum.Enum):
    """The CTest labels cmake/SushiRuntimeTests.cmake assigns, by the size a test's name states."""

    small = "small"
    medium = "medium"
    large = "large"
    quarantined = "quarantined"
    package = "package"         # installs, then builds and runs a consumer


def test(label: Label | None, distributed: bool = False, filter: str | None = None,
         build_type: BuildType = K_DEFAULT_TYPE, repeat: int = 0, module: str | None = None,
         jobs: int | None = None, build_dir: str | None = None,
         surroundings: Surroundings | None = None, runs_on: Purpose | None = None) -> int:
    """Run the tests of a built tree.

    Args:
        build_dir: The tree to run, below the project root; the tree of the type when None.
        runs_on: The machines the tree was built for; the settings when None, else this machine.
    """
    ws = surroundings or Surroundings()
    console = ws.console
    console.header("Project Test")
    root = ws.root
    cfg = ws.cfg
    purpose = choose_purpose("test", cfg.runs_on, runs_on)
    tree = build_tree(root, build_type, build_dir, distributed, cfg.toolchain, purpose)
    if not tree.is_dir():
        console.error(f"{tree.name}/ not found. "
                      f"Run `{build_command(build_type, distributed, purpose)}` first.")
        return 1
    try:
        refuse_another_toolchain(tree, cfg.toolchain, ws.driver.cached_value)
    except SushiCoreError as error:
        console.error(str(error))
        return 1
    if cmake_cache.is_stale(tree, root):
        console.error(
            f"{tree.name}/ was configured for a different source path "
            "(e.g. a Docker volume build reused on this host).\n"
            "  - run `sr build` to reconfigure it cleanly first.")
        return 1
    # ctest spawns the test binaries, so it needs the same LD_LIBRARY_PATH repair as `run`.
    env = run_environment(cfg, root, tree)
    keep_jit_cache(env, tree)
    # A module's tests carry its folder name as a label, whatever their size; the package check is its own label.
    if module is not None:
        named = f"^{re.escape(module)}$"
    elif label is Label.package:
        named = "^package$"
    else:
        named = None
    sizes = (TestLabel(label.value),) if label is not None and named is None else ()
    every_size = named is not None or label is None
    selection = select_labels(sizes or (K_EVERY_SIZE if every_size else ()))

    def run_ctest(directory: Path, **options) -> int:
        if named is not None:
            options["label_regex"] = named
        return ws.driver.ctest_run(cfg, directory, env, **options)

    # A named label is applied only by the CTest call, so a filtered shard run must not bypass it.
    tests = ModuleTests(
        profile=PROFILE, project_root=lambda: root, console=lambda: console,
        build_tree=lambda: tree, run=ws.runner.run, run_ctest=run_ctest,
        run_program=ProgramRunner(tree, ws.runner.run, env) if named is None else None,
        rebuilt=lambda directory: ws.driver.tree_is_current(cfg, directory, env),
        configured_jobs=lambda: cfg.build_jobs)
    # A sanitizer slows every test several times over, so its tree is not judged by the time limits.
    return run_tests(tests, selection, name_filter=filter, repeat=repeat, jobs=jobs,
                     every_size=every_size or label is Label.large,
                     time_limits=build_type not in (BuildType.asan, BuildType.tsan))
