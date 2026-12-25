# sanitizer_flags.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Holds the AddressSanitizer flags the toolchains share.

See cli/README.md.
"""

from __future__ import annotations

from typing import TYPE_CHECKING

if TYPE_CHECKING:
    from ..config import Config

K_ASAN_FLAGS = ("-fsanitize=address,undefined -fno-sanitize-recover=undefined "
                "-fno-omit-frame-pointer -g -O1")

K_ASAN_FLAGS_WINDOWS = (
    "-Xarch_host -fsanitize=address -fsanitize-address-use-after-return=never "
    "-fno-omit-frame-pointer -g -O1 -D_DISABLE_STL_ANNOTATION=1")


def clang_sanitizer_flags(cfg: Config) -> str:
    """Returns the flags of a clang++ on the platform of *cfg*."""
    return K_ASAN_FLAGS_WINDOWS if cfg.is_windows else K_ASAN_FLAGS


def host_pass_only(flags: str) -> str:
    """Returns *flags* with each sanitizer flag given to the host pass of a SYCL compiler alone."""
    return " ".join(f"-Xarch_host {flag}"
                    if flag.startswith(("-fsanitize", "-fno-sanitize")) else flag
                    for flag in flags.split())
