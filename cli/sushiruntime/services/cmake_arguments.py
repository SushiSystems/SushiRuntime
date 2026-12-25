# cmake_arguments.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Writes the arguments of a CMake configure on each system.

See cli/README.md.
"""

from __future__ import annotations

import os
from pathlib import Path

from sushicore import build_admission
from sushicore.toolchain_tree import toolchain_definition

from ..config import Config
from ..rocm_route import RocmRoute

#: CMAKE_CXX_FLAGS of a Windows tree before the ASan flags; it holds no -fsycl, see cli/README.md.
K_BASE_CXX_FLAGS = ""

#: An ASan build leaves the benchmark suite out; see cli/README.md.
K_ASAN_BENCHMARKS = "OFF"

#: The option of cmake/Sanitizers.cmake that adds ThreadSanitizer; only `--type tsan` sets it.
K_THREAD_SANITIZER_OPTION = "-DSR_THREAD_SANITIZER=ON"

#: What `--lean` turns off besides the tests: the example programs and the benchmarks.
K_LEAN_ARGUMENTS = ("-DSR_BUILD_EXAMPLES=OFF", "-DSR_BUILD_BENCHMARKS=OFF")


def linux_arguments(cmake: str, cfg: Config, build_dir: Path, build_type: str,
                    gpu_backend: str, dist: str, asan_flags: str, tests: bool,
                    cxx: str) -> list[str]:
    """Return the configure command of a Linux build."""
    args = [
        cmake, "-B", str(build_dir), "-G", cfg.generator,
        f"-DCMAKE_BUILD_TYPE={build_type}",
        toolchain_definition(cfg.toolchain),
        f"-DCMAKE_CXX_COMPILER={cxx}",
        # cmake/gpu/DetectGpu resolves the vendor from "auto"; "cpu" forces the OpenCL path.
        f"-DSR_GPU_BACKEND={gpu_backend}",
        f"-DSR_ENABLE_DISTRIBUTED={dist}",
        f"-DSR_BUILD_TESTS={'ON' if tests else 'OFF'}",
    ]
    if asan_flags:
        args += [
            f"-DCMAKE_CXX_FLAGS={asan_flags}",
            "-DCMAKE_EXE_LINKER_FLAGS=-fsanitize=address,undefined",
            "-DCMAKE_SHARED_LINKER_FLAGS=-fsanitize=address,undefined",
            f"-DSR_BUILD_BENCHMARKS={K_ASAN_BENCHMARKS}",
        ]
    if cfg.use_vcpkg and cfg.vcpkg_root:
        vcpkg = cfg.expand(cfg.vcpkg_root)
        args += [
            f"-DCMAKE_TOOLCHAIN_FILE={vcpkg}/scripts/buildsystems/vcpkg.cmake",
            f"-DVCPKG_ROOT={vcpkg}",
        ]
    return args


def windows_arguments(cmake: str, cfg: Config, build_dir: Path, build_type: str,
                      gpu_backend: str, dist: str, asan_flags: str, tests: bool,
                      cxx: str, rocm_route: RocmRoute | None = None) -> list[str]:
    """Return the configure command of a Windows build, whose libraries vcpkg provides."""
    vcpkg = cfg.expand(cfg.vcpkg_root)
    triplet = cfg.vcpkg_triplet

    args = [
        cmake, "-B", str(build_dir), "-G", "Ninja",
        f"-DCMAKE_BUILD_TYPE={build_type}",
        toolchain_definition(cfg.toolchain),
        f"-DCMAKE_TOOLCHAIN_FILE={vcpkg}/scripts/buildsystems/vcpkg.cmake",
        f"-DVCPKG_ROOT={vcpkg}",
        f"-DVCPKG_TARGET_TRIPLET={triplet}",
        f"-DCMAKE_MAKE_PROGRAM={cfg.expand(cfg.ninja_exe)}",
        f"-DCMAKE_CXX_COMPILER={cxx}",
        f"-DPKG_CONFIG_EXECUTABLE={cfg.expand(cfg.pkgconf_exe)}",
        f"-DCMAKE_PREFIX_PATH={vcpkg}/installed/{triplet}",
        f"-DSR_GPU_BACKEND={gpu_backend}",
        f"-DSR_ENABLE_DISTRIBUTED={dist}",
        f"-DSR_BUILD_TESTS={'ON' if tests else 'OFF'}",
    ]
    if asan_flags:
        args.append(f"-DSR_BUILD_BENCHMARKS={K_ASAN_BENCHMARKS}")
    if rocm_route is not None:
        args += rocm_route.configure_arguments(os.environ)
    else:
        args += ["-USR_ROCM_PATH", "-USR_ROCM_DEVICE_LIBS"]
    if cfg.rc_exe:
        args.append(f"-DCMAKE_RC_COMPILER={cfg.expand(cfg.rc_exe)}")
    # Always passed, so a tree configured with other flags is rewritten to these.
    cxx_flags = " ".join(flag for flag in (K_BASE_CXX_FLAGS, asan_flags) if flag)
    args += [f"-DCMAKE_CXX_FLAGS={cxx_flags}"]
    return args


def launcher_arguments(cfg: Config, tree: Path) -> list[str]:
    """Return the `-D` arguments that put every compile and link of *tree* behind the gate."""
    cache = build_admission.compiler_cache(cfg.ccache_exe)
    return [f"-D{entry}" for entry in build_admission.launcher_defines(tree, cache)]
