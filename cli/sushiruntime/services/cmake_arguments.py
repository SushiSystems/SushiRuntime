# cmake_arguments.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Writes the arguments of a CMake configure on each system.

See cli/README.md.
"""

from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path

from sushicore import build_admission
from sushicore.toolchain_tree import toolchain_definition

from ..config import Config
from ..rocm_route import RocmRoute

#: CMAKE_CXX_FLAGS of a Windows tree before the ASan flags; it holds no -fsycl, see cli/README.md.
K_BASE_CXX_FLAGS = ""

#: A build under a sanitizer leaves the benchmark suite out; see cli/README.md.
K_SANITIZER_BENCHMARKS = "OFF"

#: The option of cmake/Sanitizers.cmake that adds ThreadSanitizer; only `--type tsan` sets it.
K_THREAD_SANITIZER_OPTION = "-DSR_THREAD_SANITIZER=ON"

#: What `--lean` turns off besides the tests: the example programs and the benchmarks.
K_LEAN_ARGUMENTS = ("-DSR_BUILD_EXAMPLES=OFF", "-DSR_BUILD_BENCHMARKS=OFF")


@dataclass(frozen=True, slots=True)
class ConfigureRequest:
    """Holds what one configure of a tree is asked for."""

    tree: Path
    build_type: str
    """The CMake build type, such as ``Release``."""
    compiler: str
    gpu_backend: str
    """``auto``, which `cmake/gpu/DetectGpu.cmake` resolves, or ``cpu`` for the OpenCL path."""
    distributed: bool = False
    tests: bool = True
    lean: bool = False
    asan_flags: str = ""
    """The flags of an AddressSanitizer build, empty in any other."""
    thread_sanitizer: bool = False
    rocm_route: RocmRoute | None = None
    """The ROCm route of a Windows build that asked for one."""


def configure_command(cmake: str, cfg: Config, request: ConfigureRequest) -> list[str]:
    """Return the configure command of *request*, without the packages and the launchers."""
    system = _windows_arguments if cfg.is_windows else _linux_arguments
    generator = "Ninja" if cfg.is_windows else cfg.generator
    arguments = [
        cmake, "-B", str(request.tree), "-G", generator,
        f"-DCMAKE_BUILD_TYPE={request.build_type}",
        toolchain_definition(cfg.toolchain),
        f"-DCMAKE_CXX_COMPILER={request.compiler}",
        f"-DSR_GPU_BACKEND={request.gpu_backend}",
        f"-DSR_ENABLE_DISTRIBUTED={_switch(request.distributed)}",
        f"-DSR_BUILD_TESTS={_switch(request.tests)}",
        *system(cfg, request),
    ]
    if request.thread_sanitizer:
        arguments.append(K_THREAD_SANITIZER_OPTION)
    # A benchmark replaces operator new, which the runtime of either sanitizer defines as well.
    if request.asan_flags or request.thread_sanitizer:
        arguments.append(f"-DSR_BUILD_BENCHMARKS={K_SANITIZER_BENCHMARKS}")
    if request.lean:
        arguments += K_LEAN_ARGUMENTS
    return arguments


def _switch(on: bool) -> str:
    """Return *on* as CMake writes it."""
    return "ON" if on else "OFF"


def _linux_arguments(cfg: Config, request: ConfigureRequest) -> list[str]:
    """Return what only a Linux configure states."""
    arguments = []
    if request.asan_flags:
        arguments += [
            f"-DCMAKE_CXX_FLAGS={request.asan_flags}",
            "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined",
            "-DCMAKE_SHARED_LINKER_FLAGS=-fsanitize=address,undefined",
        ]
    if cfg.use_vcpkg and cfg.vcpkg_root:
        arguments += _vcpkg_arguments(cfg)
    return arguments


def _windows_arguments(cfg: Config, request: ConfigureRequest) -> list[str]:
    """Return what only a Windows configure states; vcpkg provides its libraries."""
    vcpkg = cfg.expand(cfg.vcpkg_root)
    arguments = [
        *_vcpkg_arguments(cfg),
        f"-DVCPKG_TARGET_TRIPLET={cfg.vcpkg_triplet}",
        f"-DCMAKE_PREFIX_PATH={vcpkg}/installed/{cfg.vcpkg_triplet}",
        f"-DCMAKE_MAKE_PROGRAM={cfg.expand(cfg.ninja_exe)}",
        f"-DPKG_CONFIG_EXECUTABLE={cfg.expand(cfg.pkgconf_exe)}",
    ]
    if request.rocm_route is not None:
        arguments += request.rocm_route.configure_arguments(os.environ)
    else:
        arguments += ["-USR_ROCM_PATH", "-USR_ROCM_DEVICE_LIBS"]
    if cfg.rc_exe:
        arguments.append(f"-DCMAKE_RC_COMPILER={cfg.expand(cfg.rc_exe)}")
    # Always passed, so a tree configured with other flags is rewritten to these.
    flags = " ".join(flag for flag in (K_BASE_CXX_FLAGS, request.asan_flags) if flag)
    return [*arguments, f"-DCMAKE_CXX_FLAGS={flags}"]


def _vcpkg_arguments(cfg: Config) -> list[str]:
    """Return the arguments that put vcpkg's toolchain file under the configure."""
    vcpkg = cfg.expand(cfg.vcpkg_root)
    return [f"-DCMAKE_TOOLCHAIN_FILE={vcpkg}/scripts/buildsystems/vcpkg.cmake",
            f"-DVCPKG_ROOT={vcpkg}"]


def launcher_arguments(cfg: Config, tree: Path) -> list[str]:
    """Return the `-D` arguments that put every compile and link of *tree* behind the gate."""
    cache = build_admission.compiler_cache(cfg.ccache_exe)
    return [f"-D{entry}" for entry in build_admission.launcher_defines(tree, cache)]
