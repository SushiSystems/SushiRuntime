# sushi_sycl.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Describes the SushiSYCL toolchain: its installed package beside the bundle's clang++.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path
from typing import TYPE_CHECKING, final

from sushicore.provision import probe

from .llvm_bundle import bundle_compiler, has_bundle_compiler, sanitizer_folders
from .sanitizer_flags import clang_sanitizer_flags
from .sycl_toolchain import EnvironmentScript, SearchFolders

if TYPE_CHECKING:
    from ..config import Config

#: The folder of an installed SushiSYCL that holds its CMake package.
K_PACKAGE_FOLDER = Path("lib") / "cmake" / "SushiSYCL"


def package_root(cfg: Config) -> Path | None:
    """Returns the prefix SushiSYCL is installed in, or None when none is named or found.

    `sushisycl_root` wins; without it the dependency roots are searched as for the bundle.
    """
    pinned = cfg.expand(cfg.sushisycl_root)
    if pinned:
        return Path(pinned)
    found = probe.installed_toolchain(
        SushiSyclToolchain.name, K_PACKAGE_FOLDER / "SushiSYCLConfig.cmake")
    return found.parents[3] if found is not None else None


@final
class SushiSyclToolchain:
    """Answers for SushiSYCL, whose sushisycl++ runs in front of a clang++ for the host."""

    name = "sushisycl"
    description = "SushiSYCL (sushisycl++). Kernels for the CPU and for the GPUs CMake finds."
    compilers = ("clang", "clang++")
    missing_compiler = "The clang++ SushiSYCL compiles the host code with is not installed."
    install_note = ""
    uses_llvm_bundle = True

    def windows_compiler(self, cfg: Config) -> str:
        """Returns the bundle's clang++, which compiles every source without a kernel."""
        return bundle_compiler(cfg)

    def is_installed(self, cfg: Config) -> bool:
        """Says whether the package and a clang++ are both there."""
        root = package_root(cfg)
        return root is not None and (root / K_PACKAGE_FOLDER).is_dir() \
            and has_bundle_compiler(cfg)

    def install_advice(self, program: str) -> str:
        """Returns the setting that names an installed package; *program* installs none."""
        return f"sushisycl_root in the config.local.toml of {program}, or SR_SUSHISYCL_ROOT"

    def search_folders(self, cfg: Config) -> SearchFolders:
        """Returns the package's folders, where its library loads its backends from."""
        root = package_root(cfg)
        if root is None or not root.is_dir():
            return SearchFolders()
        return SearchFolders(programs=(str(root / "bin"), *sanitizer_folders(cfg)),
                             libraries=(str(root / "lib"),))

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
        """Returns the folder find_package(SushiSYCL) reads, once a package is named."""
        root = package_root(cfg)
        return () if root is None else (f"-DSushiSYCL_DIR={(root / K_PACKAGE_FOLDER).as_posix()}",)
