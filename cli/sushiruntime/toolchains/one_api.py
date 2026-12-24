# one_api.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Describes the Intel oneAPI toolchain, whose compiler is icpx, or icx-cl on Windows.

See cli/README.md.
"""

from __future__ import annotations

import shutil
from pathlib import Path
from typing import TYPE_CHECKING, final

from .sycl_toolchain import SearchFolders, setup_command

if TYPE_CHECKING:
    from ..config import Config


@final
class OneApiToolchain:
    """Answers for Intel oneAPI."""

    name = "oneapi"
    description = "Intel oneAPI (icpx / icx-cl). For VTune/Advisor profiling."
    compilers = ("icx", "icpx")
    missing_compiler = "Intel oneAPI (icx-cl) is not installed."
    uses_llvm_bundle = False

    def windows_compiler(self, cfg: Config) -> str:
        """Returns the configured icx-cl."""
        return cfg.expand(cfg.icx_compiler) or "icx-cl"

    def is_installed(self, cfg: Config) -> bool:
        """Says whether icx-cl is configured or an Intel compiler is on the path."""
        if cfg.icx_compiler and Path(cfg.expand(cfg.icx_compiler)).is_file():
            return True
        return any(shutil.which(compiler) for compiler in ("icx-cl", "icpx", "icx"))

    def install_advice(self, program: str) -> str:
        """Returns the setup command of *program*."""
        return setup_command(program, self.name)

    def search_folders(self, cfg: Config) -> SearchFolders:
        """Returns none: setvars puts its folders on the paths."""
        return SearchFolders()

    def definitions(self, cfg: Config) -> tuple[str, ...]:
        """Returns none: setvars names everything find_package(IntelSYCL) reads."""
        return ()
