# config.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Loads the layered configuration of the SushiRuntime CLI.

See cli/README.md.
"""

from __future__ import annotations

from dataclasses import dataclass
from pathlib import Path

# sushicore owns the settings, the toolchains and the loader; this file adds the comparison's roots.
from sushicore.build_purpose import K_RUNS_ON_FIELD, K_RUNS_ON_VARIABLE
from sushicore.module_config import ModuleConfig
from sushicore.profile import ModuleProfile
from sushicore.stack_config import StackConfig


# PROFILE names no siblings, because SushiRuntime is the bottom of the stack; see cli/README.md.
PROFILE = ModuleProfile(
    name="SushiRuntime",
    program="sr",
    env_prefix="SR",
    root_marker="sushi-module.toml",
    default_target="sr_surface_tests",
    extra_env_overrides={
        "cuda_root": "SR_CUDA_ROOT",
        "kokkos_root": "SR_KOKKOS_ROOT",
        "taskflow_root": "SR_TASKFLOW_ROOT",
        K_RUNS_ON_FIELD: K_RUNS_ON_VARIABLE,
    },
    # The variable families the SYCL toolchains read.
    env_of_interest=("CMPLR", "ONEAPI", "SYCL", "CUDA", "INTEL"),
)


class _RuntimeModuleConfig(ModuleConfig):
    """The shared loader, plus this repo's legacy config-directory fallback.

    Every other module keeps its config in ``cli/``. SushiRuntime used to call
    that directory ``.tools`` and still honours the old name when a checkout
    predates the rename, which is the one thing it cannot take from the shared
    implementation.
    """

    def config_dir(self, root: Path | None = None) -> Path:
        root = root or self.find_project_root()
        for name in ("cli", ".tools"):  # current name first, legacy fallback
            if (root / name / "config.toml").is_file():
                return root / name
        return root / "cli"


_MODULE = _RuntimeModuleConfig(PROFILE)

find_project_root = _MODULE.find_project_root
config_dir = _MODULE.config_dir

#: Maps each field to its environment variable; `sushicore.diag.Diagnostics` reads it for `sr config`.
_ENV_OVERRIDES = PROFILE.env_overrides()


@dataclass
class Config(StackConfig):
    """Resolved, platform-specific tool configuration of the SYCL runtime's build.

    Inherits the build tools, the SYCL toolchain and its files from :class:`StackConfig`, and adds
    where the graph runtime comparison finds its contenders.
    """

    # What the commands build for; empty leaves it to each command. See cli/README.md.
    runs_on: str = ""

    # Run defaults
    target_bin: str = "sr_surface_tests"

    # The graph runtime comparison's contenders; empty is found as cli/README.md says.
    cuda_root: str = ""
    kokkos_root: str = ""
    taskflow_root: str = ""


def load_config() -> Config:
    """Load and resolve the layered configuration for the current platform.

    Precedence (low to high): repo config.toml -> workspace-shared
    config.local.toml (written by ``hub``) -> repo config.local.toml -> env -> the build above.
    """
    return _MODULE.load(Config)
