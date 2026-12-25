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

from .llvm_bundle import bundle_compiler_pair
from .sanitizer_flags import K_ASAN_FLAGS, K_ASAN_FLAGS_WINDOWS, host_pass_only
from .sycl_toolchain import EnvironmentScript, SearchFolders, setup_command

if TYPE_CHECKING:
    from ..config import Config


@final
class OneApiToolchain:
    """Answers for Intel oneAPI."""

    name = "oneapi"
    description = "Intel oneAPI (icpx / icx-cl). For VTune/Advisor profiling."
    compilers = ("icx", "icpx")
    missing_compiler = "Intel oneAPI (icx-cl) is not installed."
    install_note = "oneAPI is a download of several GB."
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

    def environment_script(self, cfg: Config) -> EnvironmentScript | None:
        """Returns setvars.sh of the configured oneAPI."""
        root = cfg.expand(cfg.oneapi_root)
        return EnvironmentScript(Path(root) / "setvars.sh", ("--force",)) if root else None

    def sanitizer_flags(self, cfg: Config) -> str:
        """Returns flags for the host pass alone: icpx warns of them in its device pass."""
        return K_ASAN_FLAGS_WINDOWS if cfg.is_windows else host_pass_only(K_ASAN_FLAGS)

    def sanitizer_substitutes(self, cfg: Config, search_path: str | None) \
            -> tuple[tuple[str, str], ...]:
        """Returns acpp and the bundle's clang++ where they are; no other clang++ has SYCL."""
        acpp = shutil.which("acpp", path=search_path)
        bundle = bundle_compiler_pair(cfg)
        return ((("gcc", acpp),) if acpp else ()) + ((bundle,) if bundle else ())

    def definitions(self, cfg: Config) -> tuple[str, ...]:
        """Returns none: setvars names everything find_package(IntelSYCL) reads."""
        return ()
