# configure_stamp.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Keeps what a tree was configured with, so a change to it configures the tree again.

See cli/README.md.
"""

from __future__ import annotations

import hashlib
from collections.abc import Mapping, Sequence
from pathlib import Path

from .cmake_arguments import K_BASE_CXX_FLAGS, K_SANITIZER_BENCHMARKS, ConfigureRequest

#: The variable that names the ROCm toolkit; one installed later has to reach the tree.
K_ROCM_ROOT = "ROCM_PATH"

#: The file of a tree that holds the stamp of its last configure.
K_STAMP_NAME = ".sushiruntime_dist"


def _flags_fingerprint(asan_flags: str) -> str:
    """Return a short digest of the compiler flags a configure passes.

    `K_BASE_CXX_FLAGS` and `K_SANITIZER_BENCHMARKS` are constants of the code, so without them a
    change here would leave an existing tree with the old flags.
    """
    material = " ".join([K_BASE_CXX_FLAGS, asan_flags, K_SANITIZER_BENCHMARKS])
    return hashlib.sha256(material.encode("utf-8")).hexdigest()[:12]


def configure_stamp(toolchain: str, request: ConfigureRequest, compiler: str,
                    package_definitions: Sequence[str], environment: Mapping[str, str]) -> str:
    """Return a key of everything a configure is given but its tree and its build type.

    Args:
        toolchain: The SYCL toolchain, which a compiler's name does not tell.
        compiler: The full path of the compiler the build settled on.
        package_definitions: The ``-D`` of the library packages and of the toolchain; a package
            in another folder has to reach the cache.
        environment: What the configure runs under; it names the ROCm toolkit CMake reads.
    """
    parts = [
        "ON" if request.distributed else "OFF",
        request.purpose.value,
        request.gpu_backend,
        request.amd_architectures,
        environment.get(K_ROCM_ROOT, ""),
        request.targets.text(),
        "ON" if request.tests else "OFF",
        toolchain,
        compiler,
        *package_definitions,
        _flags_fingerprint(request.asan_flags),
        *(["lean"] if request.lean else []),
    ]
    return "|".join(parts)


def stamp_differs(build_dir: Path, stamp_key: str) -> bool:
    """Whether the tree's configure stamp disagrees with *stamp_key*, or is absent.

    Not part of CMakeDriver.needs_configure: K_STAMP_NAME and its contents are this CLI's
    own vocabulary (see configure_stamp), not a cmake cache entry, so the generic driver
    has no way to express it. Called alongside the driver's own check, never folded into it.
    """
    stamp = build_dir / K_STAMP_NAME
    if stamp.is_file():
        return stamp.read_text().strip() != stamp_key
    # A tree without a stamp is reconfigured once, so it matches the requested configuration.
    return True
