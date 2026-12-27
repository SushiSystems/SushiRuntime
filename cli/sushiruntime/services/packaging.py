# packaging.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Turns a built tree into a redistributable archive.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

from sushicore.build_purpose import Purpose, choose_purpose
from sushicore.errors import SushiCoreError
from sushicore.provision.package_install import install_summary
from sushicore.toolchain_tree import refuse_another_toolchain

from ..config import Config
from ..env import load_build_env
from .build_trees import K_PACKAGE_TYPE, BuildType, build_command, build_tree
from .stage_tree import StageRules, StageTree, StageTreeError
from .surroundings import Surroundings


def _cpack(cfg: Config) -> str:
    """The cpack executable, resolved beside the configured cmake.

    CPack ships with CMake, so a project that pins cmake to a specific install
    and then takes cpack from PATH can end up running two different versions.

    :param cfg: Loaded CLI configuration.
    :return: A path to cpack, or the bare name when cmake is not pinned either.
    """
    if not cfg.cmake_exe:
        return "cpack"
    cmake_path = Path(cfg.expand(cfg.cmake_exe))
    candidate = cmake_path.with_name("cpack" + cmake_path.suffix)
    return str(candidate) if candidate.is_file() else "cpack"


def package(prefix: str | None = None, archive: bool = True, force: bool = False,
            build_dir: str | None = None, build_type: BuildType = K_PACKAGE_TYPE,
            surroundings: Surroundings | None = None, distributed: bool = False,
            runs_on: Purpose | None = None) -> int:
    """Install the built tree to a prefix and archive it.

    :param prefix: Where to install. Defaults to build/dist under the project root.
    :param archive: Whether to run CPack over the configured generators.
    :param force: Whether a prefix holding files this command did not stage is cleared.
    :param build_dir: The built tree to install from, below the project root. Defaults to the
        tree of *build_type*.
    :param build_type: The build type whose tree is installed when no *build_dir* is given.
    :param surroundings: What the command prints through, runs commands with and reads its
        checkout from; the CLI's own when None.
    :param distributed: Whether the tree with the distributed layer is installed.
    :param runs_on: The machines the tree was built for; the settings when None, else any machine.
    :return: 0 when every requested step succeeded, non-zero on the first failure.
    """
    ws = surroundings or Surroundings()
    console = ws.console
    console.header("Project Package")
    root = ws.root
    cfg = ws.cfg
    purpose = choose_purpose("package", cfg.runs_on, runs_on)
    built = build_tree(root, build_type, build_dir, distributed, cfg.toolchain, purpose)

    if not (built / "CMakeCache.txt").is_file():
        console.error(f"No configured build tree at {built}. "
                      f"Run `{build_command(build_type, distributed, purpose)}` first.")
        return 1

    try:
        refuse_another_toolchain(built, cfg.toolchain, ws.driver.cached_value)
    except SushiCoreError as error:
        console.error(str(error))
        return 1

    default_stage = root / "build" / "dist"
    stage = Path(cfg.expand(prefix)).resolve() if prefix else default_stage
    tree = StageTree(stage)
    rules = StageRules(project_root=root, home=Path.home(), build_dir=built,
                       default_stage=default_stage)
    try:
        tree.check(rules, force=force)
        env = load_build_env(cfg, root, built)
        if stage.is_dir():
            console.info(f"Clearing previous stage tree at {stage}")
        tree.reset()
    except StageTreeError as error:
        console.error(str(error))
        return 1

    install = [ws.driver.cmake(cfg), "--install", str(built), "--prefix", str(stage)]
    console.command(" ".join(install))
    code, out, err = ws.runner.capture(install, root, env)
    output = out + err
    if code != 0:
        console.error(f"cmake --install exited {code}:\n{output.rstrip()}")
        return code
    console.info(install_summary(output, stage))

    if archive:
        cpack_config = built / "CPackConfig.cmake"
        if cpack_config.is_file():
            console.info("Building the archive...")
            rc = ws.runner.run([_cpack(cfg), "--config", str(cpack_config)], built, env)
            if rc != 0:
                console.error("CPack failed.")
                return rc
        else:
            console.warn(f"No {cpack_config.name} in the build tree; skipping the archive.")

    console.success(f"Package ready at {stage}")
    console.info("Run `sr test --label package` to check it actually works.")
    return 0
