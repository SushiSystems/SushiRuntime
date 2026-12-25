# discovery.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Locates built executables under SushiRuntime's build tree.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

from sushicore.discovery import ExecutableIndex

from ..config import PROFILE

_INDEX = ExecutableIndex(skip_dirs=PROFILE.sibling_skip_dirs())

resolve = _INDEX.resolve


def program_in(folder: Path, name: str) -> Path | None:
    """Return the program *name* that lies in *folder*, with or without .exe, or None."""
    for candidate in (folder / f"{name}.exe", folder / name):
        if candidate.is_file():
            return candidate
    return None
