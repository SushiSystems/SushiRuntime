# intel_llvm.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Describes the intel/llvm toolchain, whose clang++ compiles SYCL with -fsycl.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path
from typing import TYPE_CHECKING, final

from .llvm_bundle import bundle_compiler, has_bundle_compiler, sanitizer_folders
from .sanitizer_flags import clang_sanitizer_flags
from .sycl_toolchain import EnvironmentScript, SearchFolders, setup_command

if TYPE_CHECKING:
    from ..config import Config


@final
class IntelLlvmToolchain:
    """Answers for the intel/llvm bundle."""

    name = "intel-llvm"
    description = "Primary, vendor-neutral. intel/llvm nightly (clang++ -fsycl)."
    compilers = ("clang", "clang++")
    missing_compiler = "The intel/llvm bundle (clang++) is not installed."
    install_note = ""
    uses_llvm_bundle = True

    def windows_compiler(self, cfg: Config) -> str:
        """Returns the bundle's clang++."""
        return bundle_compiler(cfg)

    def is_installed(self, cfg: Config) -> bool:
        """Says whether the bundle holds clang++."""
        return has_bundle_compiler(cfg)

    def install_advice(self, program: str) -> str:
        """Returns the setup command of *program*."""
        return setup_command(program, self.name)

    def search_folders(self, cfg: Config) -> SearchFolders:
        """Returns the bundle's own folders and those of its sanitizer DLLs."""
        root = cfg.resolved_llvm_root()
        if not root or not Path(root).is_dir():
            return SearchFolders()
        return SearchFolders(programs=(str(Path(root) / "bin"), *sanitizer_folders(cfg)),
                             libraries=(str(Path(root) / "lib"),))

    def environment_script(self, cfg: Config) -> EnvironmentScript | None:
        """Returns none: its programs need folders on the paths and no script."""
        return None

    def sanitizer_flags(self, cfg: Config) -> str:
        """Returns the flags of the bundle's clang++."""
        return clang_sanitizer_flags(cfg)

    def sanitizer_substitutes(self, cfg: Config, search_path: str | None) \
            -> tuple[tuple[str, str], ...]:
        """Returns none: its own compiler sanitizes."""
        return ()

    def definitions(self, cfg: Config) -> tuple[str, ...]:
        """Returns none: CMake finds the headers beside the compiler."""
        return ()
