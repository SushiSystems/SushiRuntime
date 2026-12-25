# llvm_bundle.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Finds the clang++ of the intel/llvm bundle.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path
from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from ..config import Config


def bundle_compiler(cfg: Config) -> str:
    """Returns the bundle's clang++, or the bare name when no bundle is found."""
    folder = cfg.llvm_bin()
    return str(Path(folder) / clang_name(cfg)) if folder else "clang++"


def has_bundle_compiler(cfg: Config) -> bool:
    """Says whether a bundle that holds clang++ is found."""
    folder = cfg.llvm_bin()
    return bool(folder) and (Path(folder) / clang_name(cfg)).is_file()


def bundle_compiler_pair(cfg: Config) -> tuple[str, str] | None:
    """Returns the bundle's clang and clang++, or None when no bundle that holds them is found."""
    if not has_bundle_compiler(cfg):
        return None
    compiler = Path(bundle_compiler(cfg))
    return str(compiler.with_name(compiler.name.replace("++", ""))), str(compiler)


def sanitizer_folders(cfg: Config) -> tuple[str, ...]:
    """Returns the folders of the bundle's sanitizer DLLs, which exist on Windows only."""
    root = cfg.resolved_llvm_root()
    if not cfg.is_windows or not root:
        return ()
    return tuple(str(folder) for folder in
                 sorted((Path(root) / "lib" / "clang").glob("*/lib/windows")))


def clang_name(cfg: Config) -> str:
    """Returns the file name of clang++ on the platform of *cfg*."""
    return "clang++.exe" if cfg.is_windows else "clang++"
