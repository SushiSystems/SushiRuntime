# test_gpu_cards_of_a_machine.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that a build compiles for every card of the machine, whoever made it and whenever it came.

See cli/README.md.
"""

from __future__ import annotations

import sys
from pathlib import Path

import pytest
from cmake_runs import configure_project

pytestmark = pytest.mark.medium

K_GPU_DIR = Path(__file__).resolve().parents[2] / "cmake" / "gpu"

#: A project that asks for the backends, with the drivers' answers read from text files.
K_PROJECT = """\
cmake_minimum_required(VERSION 3.20)
project(gpu NONE)
function(sushi_sycl_takes_driver_options out)
    set(${{out}} TRUE PARENT_SCOPE)
endfunction()
function(sushi_sycl_takes_device out device)
    set(${{out}} TRUE PARENT_SCOPE)
    if(device STREQUAL "amd_gpu_gfx1250")
        set(${{out}} FALSE PARENT_SCOPE)
    endif()
endfunction()
function(sushi_sycl_brings_gpu_tools out device)
    set(${{out}} FALSE PARENT_SCOPE)
endfunction()
set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH FALSE)
set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH FALSE)
set(SR_GPU_SKIP_INTEGRATED ON)
include("{gpu}/AmdAgents.cmake")
function(sushiruntime_gpu_read_amd_agents out_cards out_integrated toolkit_root)
    file(READ "{folder}/amd.txt" cards)
    set(${{out_cards}} "${{cards}}" PARENT_SCOPE)
    set(${{out_integrated}} "gfx1036" PARENT_SCOPE)
endfunction()
include("{gpu}/GpuBackend.cmake")
include("{gpu}/DetectGpu.cmake")
message(STATUS "DEVICES=${{SR_GPU_DEVICES}}")
"""


@pytest.fixture
def devices_of(tmp_path):
    """Returns a function that configures one tree for the cards given and names its devices."""
    folder = tmp_path / "project"
    folder.mkdir()
    (folder / "CMakeLists.txt").write_text(
        K_PROJECT.format(gpu=K_GPU_DIR.as_posix(), folder=folder.as_posix()), encoding="utf-8")
    smi = folder / "smi.py"
    smi.write_text("import pathlib\n"
                   "print(pathlib.Path(__file__).with_name('nvidia.txt').read_text())\n",
                   encoding="utf-8")

    def configure(nvidia: str, amd: str, **cache: str) -> list[str]:
        """Configures the tree of this test, a second time when it is there."""
        (folder / "nvidia.txt").write_text(nvidia, encoding="utf-8")
        (folder / "amd.txt").write_text(amd, encoding="utf-8")
        result = configure_project(
            folder, tmp_path / "build", SR_NVCC="/fake/nvcc", SR_HIPCC="/fake/hipcc",
            **{"_sr_nvidia_smi:STRING": f"{Path(sys.executable).as_posix()};-I;{smi.as_posix()}"},
            **cache)
        assert result.returncode == 0, result.stderr
        return next(line.partition("DEVICES=")[2].split(";")
                    for line in result.stdout.splitlines() if "DEVICES=" in line)

    return configure


def test_an_nvidia_and_an_amd_card_are_both_compiled_for(devices_of):
    """An RTX 3080 and an RX 9060 XT, beside the GPU of a Ryzen, which is left out."""
    assert devices_of("8.6", "gfx1200") == ["cpu", "nvidia_gpu_sm_86", "amd_gpu_gfx1200"]


def test_a_card_added_later_reaches_a_tree_that_was_configured_before(devices_of):
    """The architectures the first configure found are found again and not kept."""
    assert devices_of("8.6", "") == ["cpu", "nvidia_gpu_sm_86"]
    assert devices_of("8.6\n12.0", "gfx1200") == [
        "cpu", "nvidia_gpu_sm_86", "nvidia_gpu_sm_120", "amd_gpu_gfx1200"]


def test_a_card_newer_than_the_compiler_leaves_the_others_their_build(devices_of):
    """The whole build failed for a GPU the compiler has no name for."""
    assert devices_of("8.6", "gfx1200;gfx1250") == ["cpu", "nvidia_gpu_sm_86", "amd_gpu_gfx1200"]
    assert devices_of("8.6", "gfx1250") == ["cpu", "nvidia_gpu_sm_86"]


@pytest.mark.parametrize("cuda, amd, devices", [
    ("89", "", ["cpu", "nvidia_gpu_sm_89"]),
    ("", "", ["cpu"]),
    ("61;86", "gfx1036", ["cpu", "nvidia_gpu_sm_61", "nvidia_gpu_sm_86", "amd_gpu_gfx1036"]),
    ("86", "gfx1250", ["cpu", "nvidia_gpu_sm_86"]),
], ids=["one_maker", "none", "integrated_too", "newer_than_the_compiler"])
def test_the_gpus_the_cli_names_stand_in_for_the_probe(devices_of, cuda, amd, devices):
    """The machine holds an RTX 3080 and an RX 9060 XT, and the person chose something else."""
    assert devices_of("8.6", "gfx1200", SR_MACHINE_CUDA_ARCH=cuda,
                      SR_MACHINE_AMD_ARCH=amd) == devices


def test_a_changed_choice_reaches_a_tree_that_was_configured_before(devices_of):
    """A card turned off is not compiled for because an earlier configure was."""
    both = {"SR_MACHINE_CUDA_ARCH": "86", "SR_MACHINE_AMD_ARCH": "gfx1200"}
    assert devices_of("8.6", "gfx1200", **both) == ["cpu", "nvidia_gpu_sm_86", "amd_gpu_gfx1200"]
    assert devices_of("8.6", "gfx1200", **{**both, "SR_MACHINE_CUDA_ARCH": ""}) == [
        "cpu", "amd_gpu_gfx1200"]


def test_an_architecture_the_caller_stated_outranks_the_choice(devices_of):
    """SR_AMD_ARCH of the environment names a card the choice leaves out."""
    assert devices_of("8.6", "", SR_AMD_ARCH="gfx1036", SR_MACHINE_CUDA_ARCH="",
                      SR_MACHINE_AMD_ARCH="") == ["cpu", "amd_gpu_gfx1036"]


def test_an_architecture_the_caller_stated_is_kept(devices_of):
    """A later configure without the option still builds for it."""
    assert devices_of("8.6", "", SR_CUDA_ARCH="75") == ["cpu", "nvidia_gpu_sm_75"]
    assert devices_of("8.6", "") == ["cpu", "nvidia_gpu_sm_75"]
