# configure_stamp.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Keeps what a tree was configured with, so a change to it configures the tree again.

See cli/README.md.
"""

from __future__ import annotations

import hashlib
from pathlib import Path

from .cmake_arguments import K_ASAN_BENCHMARKS, K_BASE_CXX_FLAGS

#: The file of a tree that holds the stamp of its last configure.
K_STAMP_NAME = ".sushiruntime_dist"


def _flags_fingerprint(asan_flags: str) -> str:
    """A short digest of the compiler flags this configure passes.

    These end up in the cache as CMAKE_CXX_FLAGS, which is as configure-affecting
    as any option — but they are constants of the code rather than arguments, so
    editing one changes what a fresh tree would get while leaving an existing tree
    untouched. That is how a fix to the ASan flags produced a build that kept
    failing with the old flags on its command line, indistinguishable from the fix
    not working. Folding them into the stamp makes an edit here self-healing.
    """
    material = " ".join([
        K_BASE_CXX_FLAGS,
        asan_flags,
        K_ASAN_BENCHMARKS,
    ])
    return hashlib.sha256(material.encode("utf-8")).hexdigest()[:12]


def configure_stamp(dist: str, gpu_backend: str,
                    tests: bool, toolchain: str, cxx: str,
                    sushi_definitions: tuple[str, ...] = (), lean: bool = False,
                    rocm_route: str = "", asan_flags: str = "") -> str:
    """A stable key of every configure-affecting knob but the build type.

    The build type picks the tree, so it is not part of the key. Keying on the full tuple
    forces a reconfigure whenever any of these change — including the flag
    constants themselves, via _flags_fingerprint().

    ``toolchain`` and ``cxx``, the full path of the compiler the build settled on, decide
    -DSUSHI_SYCL_TOOLCHAIN and -DCMAKE_CXX_COMPILER, which makes them as configure-affecting as
    the build type.

    ``sushi_definitions`` are the ``-D<Package>_DIR`` of the library packages and the
    ``-D<NAME>_DIR`` of any pin that is not one: a pin moved to another checkout, or a package
    in another folder, has to reach the cache the same way. ``lean`` leaves out the examples
    and the benchmarks as well as the tests. ``rocm_route`` is the fingerprint of the ROCm route
    the configure was handed, empty when it was handed none.
    """
    return (f"{dist}|{gpu_backend}|{rocm_route}|{'ON' if tests else 'OFF'}"
            f"|{toolchain}|{cxx}|{'|'.join(sushi_definitions)}|{_flags_fingerprint(asan_flags)}"
            f"{'|lean' if lean else ''}")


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
