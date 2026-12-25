# adaptive_cpp.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Describes the AdaptiveCpp toolchain, whose driver is acpp.

See cli/README.md.
"""

from __future__ import annotations

import shutil
from pathlib import Path
from typing import TYPE_CHECKING, final

from sushicore.provision import probe

from .sanitizer_flags import K_ASAN_FLAGS
from .sycl_toolchain import EnvironmentScript, SearchFolders, setup_command

if TYPE_CHECKING:
    from ..config import Config


@final
class AdaptiveCppToolchain:
    """Answers for AdaptiveCpp."""

    name = "adaptivecpp"
    description = "Secondary, vendor-neutral, smallest. AdaptiveCpp (acpp)."
    # acpp is C++-only, so the C slot holds a plain C compiler the CXX-only project never runs.
    compilers = ("gcc", "acpp")
    missing_compiler = "AdaptiveCpp (acpp) is not installed."
    install_note = ""
    uses_llvm_bundle = False

    def windows_compiler(self, cfg: Config) -> str:
        """Returns the configured acpp."""
        return cfg.expand(cfg.acpp_exe) or "acpp"

    def is_installed(self, cfg: Config) -> bool:
        """Says whether acpp is configured, provisioned or on the path."""
        if cfg.acpp_exe and Path(cfg.expand(cfg.acpp_exe)).is_file():
            return True
        if any(probe.installed_toolchain(self.name, Path("bin") / launcher)
               for launcher in ("acpp.bat", "acpp")):
            return True
        return shutil.which("acpp") is not None

    def install_advice(self, program: str) -> str:
        """Returns the setup command of *program*."""
        return setup_command(program, self.name)

    def search_folders(self, cfg: Config) -> SearchFolders:
        """Returns the folders of the configured acpp."""
        acpp = cfg.expand(cfg.acpp_exe)
        if not acpp or not Path(acpp).is_file():
            return SearchFolders()
        return SearchFolders(programs=(str(Path(acpp).parent),),
                             libraries=(str(Path(acpp).parent.parent / "lib"),))

    def environment_script(self, cfg: Config) -> EnvironmentScript | None:
        """Returns none: its programs need folders on the paths and no script."""
        return None

    def sanitizer_flags(self, cfg: Config) -> str:
        """Returns the plain flags on every platform: acpp has no device pass to keep them from."""
        return K_ASAN_FLAGS

    def sanitizer_substitutes(self, cfg: Config, search_path: str | None) \
            -> tuple[tuple[str, str], ...]:
        """Returns none: its own compiler sanitizes."""
        return ()

    def definitions(self, cfg: Config) -> tuple[str, ...]:
        """Returns none: find_package(AdaptiveCpp) follows the compiler."""
        return ()
