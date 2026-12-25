# cmake_runs.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Runs CMake over the small projects and scripts the tests of the CMake files write."""

from __future__ import annotations

import shutil
import subprocess
from pathlib import Path

import pytest


def _cmake() -> str:
    """Returns the cmake of the machine, or skips the test where there is none."""
    program = shutil.which("cmake")
    if program is None:
        pytest.skip("no cmake on PATH")
    return program


def configure_project(source: Path, build: Path, **cache: str) -> subprocess.CompletedProcess:
    """Configures *source* into *build* with the *cache* entries.

    A generator is named because without one CMake searches the machine for Visual Studio on
    Windows. The projects enable no language, so no file is ever built with it.
    """
    program = _cmake()
    arguments = [program, "-S", str(source), "-B", str(build), "-G", "Unix Makefiles",
                 f"-DCMAKE_MAKE_PROGRAM={Path(program).as_posix()}"]
    arguments += [f"-D{name}={value}" for name, value in cache.items()]
    return subprocess.run(arguments, capture_output=True, text=True, check=False)


def run_script(script: Path) -> subprocess.CompletedProcess:
    """Runs *script* with ``cmake -P``."""
    return subprocess.run([_cmake(), "-P", str(script)], capture_output=True, text=True,
                          check=False)
