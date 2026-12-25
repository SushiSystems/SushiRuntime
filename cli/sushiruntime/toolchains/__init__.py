# __init__.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Lists the SYCL toolchains `sr` builds with.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

from .adaptive_cpp import AdaptiveCppToolchain
from .intel_llvm import IntelLlvmToolchain
from .one_api import OneApiToolchain
from .sushi_sycl import SushiSyclToolchain
from .sycl_toolchain import EnvironmentScript, SearchFolders, SyclToolchain

__all__ = ["K_DEFAULT_TOOLCHAIN", "K_TOOLCHAINS", "EnvironmentScript", "SearchFolders",
           "SyclToolchain", "toolchain_named", "toolchain_of"]

#: Every toolchain, in the order `sr toolchain` lists them.
K_TOOLCHAINS: tuple[SyclToolchain, ...] = (
    IntelLlvmToolchain(), AdaptiveCppToolchain(), OneApiToolchain(), SushiSyclToolchain())

#: The toolchain of a configuration that names none, or one `sr` does not know.
K_DEFAULT_TOOLCHAIN: SyclToolchain = K_TOOLCHAINS[0]


def toolchain_named(name: str) -> SyclToolchain:
    """Returns the toolchain *name*, or the default one when none has that name."""
    return next((toolchain for toolchain in K_TOOLCHAINS if toolchain.name == name),
                K_DEFAULT_TOOLCHAIN)


def toolchain_of(compiler: str, selected: SyclToolchain) -> SyclToolchain:
    """Returns the toolchain whose C++ compiler is *compiler*; *selected* when it is, or none is."""
    name = Path(compiler).name
    return next((toolchain for toolchain in (selected, *K_TOOLCHAINS)
                 if toolchain.compilers[1] == name), selected)
