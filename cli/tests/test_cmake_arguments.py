# test_cmake_arguments.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that a configure states the AMD ISAs the caller asked for, on every system.

See cli/README.md.
"""

from __future__ import annotations

from pathlib import Path

import pytest
from sushicore.devices import KernelTargets

from sushiruntime.config import Config
from sushiruntime.services.cmake_arguments import ConfigureRequest, configure_command

pytestmark = pytest.mark.small


@pytest.mark.parametrize("platform", ["windows", "linux"])
@pytest.mark.parametrize("architectures, stated", [
    ("gfx1036;gfx1100", "-DSR_AMD_ARCH=gfx1036;gfx1100"),
    ("", "-USR_AMD_ARCH"),
], ids=["stated", "probed"])
def test_the_amd_isas_are_stated_or_probed_for_again(platform, architectures, stated):
    """An entry left in the cache would keep a tree on the card it was first configured with."""
    command = configure_command(
        "cmake", Config(platform=platform, vcpkg_root="C:/vcpkg"),
        ConfigureRequest(Path("build"), "Release", "clang++", "auto",
                         amd_architectures=architectures))

    assert [part for part in command if "SR_AMD_ARCH" in part] == [stated]


@pytest.mark.parametrize("targets, options", [
    (KernelTargets(), ["-DSR_MACHINE_CUDA_ARCH=", "-DSR_MACHINE_AMD_ARCH="]),
    (KernelTargets({"nvidia": ("sm_86", "sm_61"), "amd": ("gfx1200",)}),
     ["-DSR_MACHINE_CUDA_ARCH=61;86", "-DSR_MACHINE_AMD_ARCH=gfx1200"]),
], ids=["no_gpu", "two_makers"])
def test_cmake_is_told_which_gpus_the_build_serves(targets, options):
    """An option is passed for each maker, empty too, or CMake would probe for the cards."""
    command = configure_command(
        "cmake", Config(platform="linux"),
        ConfigureRequest(Path("build"), "Release", "clang++", "auto", targets=targets))

    assert [part for part in command if "SR_MACHINE_" in part] == options
