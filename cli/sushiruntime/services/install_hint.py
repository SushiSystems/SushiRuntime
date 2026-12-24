# install_hint.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""The one command every message about a missing SYCL toolchain names."""

from __future__ import annotations

from ..config import PROFILE
from ..toolchains import toolchain_named


def toolchain_install_command(name: str) -> str:
    """Returns what installs toolchain *name*: a command of `sr`, or a setting to write."""
    return toolchain_named(name).install_advice(PROFILE.program)
