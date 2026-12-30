# test_gpu_backend_resolution.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests that GPU backend selection targets a set of vendors and drops those with no hardware.

See cli/README.md.
"""

import subprocess

from pathlib import Path

import pytest
from cmake_runs import configure_project

pytestmark = pytest.mark.medium


GPU_DIR = Path(__file__).resolve().parents[2] / "cmake" / "gpu"


def _configure(tmp_path: Path, brings_tools_for: str = "none",
               **cache) -> subprocess.CompletedProcess:
    """Configure for a toolchain that has tools of its own for devices named *brings_tools_for*."""
    source = tmp_path / "project"
    source.mkdir(exist_ok=True)
    (source / "CMakeLists.txt").write_text(
        "cmake_minimum_required(VERSION 3.20)\n"
        "project(gpu NONE)\n"
        # The vendor files ask it of sushicore's module, which needs a toolchain to answer.
        "function(sushi_sycl_takes_driver_options out)\n"
        "    set(${out} TRUE PARENT_SCOPE)\n"
        "endfunction()\n"
        "function(sushi_sycl_takes_device out device)\n"
        "    set(${out} TRUE PARENT_SCOPE)\n"
        "    if(device STREQUAL \"amd_gpu_gfx1250\")\n"
        "        set(${out} FALSE PARENT_SCOPE)\n"
        "    endif()\n"
        "endfunction()\n"
        "function(sushi_sycl_brings_gpu_tools out device)\n"
        "    set(${out} FALSE PARENT_SCOPE)\n"
        f"    if(device MATCHES \"^{brings_tools_for}\")\n"
        "        set(${out} TRUE PARENT_SCOPE)\n"
        "    endif()\n"
        "endfunction()\n"
        "function(sushi_sycl_portable_devices out)\n"
        "    set(${out} nvidia_gpu_sm_75-generic amd_gpu_gfx10-3-generic amd_gpu_gfx11-generic\n"
        "        spir64 PARENT_SCOPE)\n"
        "endfunction()\n"
        # The two settings below keep find_program off the host's search paths; see cli/README.md.
        "set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH FALSE)\n"
        "set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH FALSE)\n"
        f'include("{(GPU_DIR / "GpuBackend.cmake").as_posix()}")\n'
        f'include("{(GPU_DIR / "DetectGpu.cmake").as_posix()}")\n'
        'message(STATUS "RESOLVED=${SR_GPU_BACKEND_RESOLVED}")\n'
        'message(STATUS "DEVICES=${SR_GPU_DEVICES}")\n',
        encoding="utf-8",
    )

    return configure_project(source, tmp_path / "build", **cache)


def _flat(text: str) -> str:
    """CMake reflows a diagnostic across lines, so a phrase is only contiguous without them."""
    return " ".join(text.split())


def _reported(result: subprocess.CompletedProcess, key: str) -> list[str]:
    for line in result.stdout.splitlines():
        marker = f"{key}="
        if marker in line:
            return [entry for entry in line.split(marker, 1)[1].strip().split(";") if entry]
    raise AssertionError(f"configure never reported {key}:\n{result.stdout}\n{result.stderr}")


def test_an_explicit_list_targets_every_vendor_in_it(tmp_path):
    """The request that used to be rejected outright is the one this change exists for."""
    result = _configure(
        tmp_path,
        SR_GPU_BACKEND="cuda;rocm",
        SR_CUDA_ARCH="89",
        SR_AMD_ARCH="gfx1030",
    )

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cuda", "rocm"]
    assert _reported(result, "DEVICES") == [
        "cpu",
        "nvidia_gpu_sm_89",
        "amd_gpu_gfx1030",
    ]


def test_auto_requests_every_toolkit_it_finds(tmp_path):
    """Auto-detect stops at the first toolkit no longer -- it collects them.

    Both arches are stated so the vendor files skip their hardware probes; what is under test
    here is the request auto builds, not what the cards report.
    """
    result = _configure(
        tmp_path,
        SR_NVCC="/fake/nvcc",
        SR_HIPCC="/fake/hipcc",
        SR_CUDA_ARCH="89",
        SR_AMD_ARCH="gfx1030",
    )

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cuda", "rocm"]


def test_a_vendor_with_no_hardware_drops_out_and_the_others_survive(tmp_path):
    """Finding a toolkit proves a compiler, not a card, and the two must not share a fate.

    This is the case that makes auto safe to widen: a machine with both toolkits installed and
    one card present builds for the card it has, rather than for a GPU that is not there.
    """
    result = _configure(
        tmp_path,
        SR_NVCC="/fake/nvcc",
        SR_HIPCC="/fake/hipcc",
        SR_CUDA_ARCH="89",
    )

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cuda"]
    assert _reported(result, "DEVICES") == ["cpu", "nvidia_gpu_sm_89"]
    assert "amdgcn" not in result.stdout


def test_a_gpu_that_is_asked_for_without_its_toolkit_is_named(tmp_path):
    """The package would otherwise lack kernels its key says it has, and nobody would know."""
    result = _configure(tmp_path, SR_NVCC="/fake/nvcc", SR_MACHINE_CUDA_ARCH="86",
                        SR_MACHINE_AMD_ARCH="gfx1200")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "DEVICES") == ["cpu", "nvidia_gpu_sm_86"]
    assert "gfx1200, and no rocm toolkit was found" in _flat(result.stderr)


def test_regression_a_toolchain_with_its_own_tools_needs_no_toolkit(tmp_path):
    """SushiSYCL never runs nvcc, and a machine without it got a build for the processor alone.

    AMD stands for the maker, since a toolkit of CUDA is found through the registry of Windows.
    """
    result = _configure(tmp_path, brings_tools_for="amd_gpu_", SR_NVCC="/fake/nvcc",
                        SR_MACHINE_CUDA_ARCH="", SR_MACHINE_AMD_ARCH="gfx1200")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "DEVICES") == ["cpu", "amd_gpu_gfx1200"]
    assert "no rocm toolkit was found" not in _flat(result.stderr)


def test_every_vendor_declining_falls_back_to_cpu(tmp_path):
    """A guessed set that empties out is a CPU build, and must be reported as one.

    Reporting it as 'rocm' would tell the reader this build carries an amdgcn triple it does
    not have.
    """
    result = _configure(tmp_path, SR_HIPCC="/fake/hipcc")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cpu"]
    assert _reported(result, "DEVICES") == ["cpu"]


def test_a_named_vendor_with_no_hardware_fails_instead_of_declining(tmp_path):
    """Declining is for a guess. Naming a vendor and not its architecture is the omission."""
    result = _configure(tmp_path, SR_GPU_BACKEND="rocm")

    assert result.returncode != 0
    assert "SR_AMD_ARCH could not be resolved" in _flat(result.stderr)


def test_a_stated_architecture_the_compiler_refuses_stops_the_configure(tmp_path):
    """Leaving out what a person asked for by name would hide it."""
    result = _configure(tmp_path, SR_GPU_BACKEND="rocm", SR_AMD_ARCH="gfx1250")

    assert result.returncode != 0
    assert "SR_AMD_ARCH names gfx1250" in _flat(result.stderr)


def test_cpu_cannot_be_combined_with_a_vendor(tmp_path):
    """'cpu' is not a member of the set; it is the statement that the set is empty."""
    result = _configure(tmp_path, SR_GPU_BACKEND="cuda;cpu", SR_CUDA_ARCH="89")

    assert result.returncode != 0
    assert "is not one backend among others" in _flat(result.stderr)


def test_an_unknown_vendor_is_rejected(tmp_path):
    """A typo must not be read as a vendor that silently contributes nothing."""
    result = _configure(tmp_path, SR_GPU_BACKEND="cuda;nvidia", SR_CUDA_ARCH="89")

    assert result.returncode != 0
    assert "which is not a GPU backend" in _flat(result.stderr)


def test_cpu_alone_still_resolves_to_cpu(tmp_path):
    """The terminal value keeps working, and keeps producing no offload triple."""
    result = _configure(tmp_path, SR_GPU_BACKEND="cpu")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cpu"]
    assert _reported(result, "DEVICES") == ["cpu"]


def test_the_legacy_switch_still_names_cuda(tmp_path):
    """SR_ENABLE_CUDA=ON is the old spelling of an explicit request and stays one.

    It has to survive the rewrite as *explicit*, or a machine using it would start declining
    where it used to fail, which is the quiet downgrade the flag's own comment warns about.
    """
    result = _configure(tmp_path, SR_ENABLE_CUDA="ON", SR_CUDA_ARCH="89")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cuda"]


K_PORTABLE_DEVICES = ["cpu", "nvidia_gpu_sm_75-generic", "amd_gpu_gfx10-3-generic",
                      "amd_gpu_gfx11-generic", "spir64"]


def test_a_build_for_any_machine_compiles_for_the_devices_of_the_toolchain(tmp_path):
    """The cards of the build machine have no say in what other machines need."""
    result = _configure(tmp_path, SR_ANY_MACHINE="ON", SR_NVCC="/fake/nvcc",
                        SR_HIPCC="/fake/hipcc")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "RESOLVED") == ["cuda", "rocm", "intel"]
    assert _reported(result, "DEVICES") == K_PORTABLE_DEVICES


def test_the_gpus_the_cli_names_have_no_say_in_a_build_for_any_machine(tmp_path):
    """They are those of the machine that builds."""
    result = _configure(tmp_path, SR_ANY_MACHINE="ON", SR_NVCC="/fake/nvcc",
                        SR_HIPCC="/fake/hipcc", SR_MACHINE_CUDA_ARCH="86",
                        SR_MACHINE_AMD_ARCH="")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "DEVICES") == K_PORTABLE_DEVICES


def test_a_second_configure_asks_the_toolchain_again(tmp_path):
    """The first answer lies in the cache and is not taken for a list somebody stated."""
    settings = {"SR_NVCC": "/fake/nvcc", "SR_HIPCC": "/fake/hipcc"}
    _configure(tmp_path, SR_ANY_MACHINE="ON", **settings)

    again = _configure(tmp_path, SR_ANY_MACHINE="ON", **settings)
    for_this_machine = _configure(tmp_path, SR_ANY_MACHINE="OFF", **settings)

    assert _reported(again, "DEVICES") == K_PORTABLE_DEVICES
    assert _reported(for_this_machine, "DEVICES") == ["cpu"]


def test_a_missing_toolkit_stops_a_build_for_any_machine(tmp_path):
    """A kit without the kernels of one maker is found out on somebody else's machine."""
    result = _configure(tmp_path, SR_ANY_MACHINE="ON", SR_NVCC="/fake/nvcc")

    assert result.returncode != 0
    assert "compiles kernels for rocm too, and its toolkit was not found" in _flat(result.stderr)


def test_regression_a_build_for_any_machine_needs_no_toolkit_of_a_maker_with_own_tools(tmp_path):
    """The same search for a toolkit stopped the build."""
    result = _configure(tmp_path, brings_tools_for="amd_gpu_", SR_ANY_MACHINE="ON",
                        SR_NVCC="/fake/nvcc")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "DEVICES") == K_PORTABLE_DEVICES


def test_a_stated_architecture_wins_over_the_toolchains_list(tmp_path):
    """A list written out is the strongest word, and the other makers keep theirs."""
    result = _configure(tmp_path, SR_ANY_MACHINE="ON", SR_NVCC="/fake/nvcc",
                        SR_HIPCC="/fake/hipcc", SR_CUDA_ARCH="86")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "DEVICES") == ["cpu", "nvidia_gpu_sm_86", *K_PORTABLE_DEVICES[2:]]


def test_a_named_vendor_gets_the_architectures_of_the_toolchain(tmp_path):
    """Naming one maker narrows the list to its cards and leaves which cards to the toolchain."""
    result = _configure(tmp_path, SR_ANY_MACHINE="ON", SR_GPU_BACKEND="rocm",
                        SR_HIPCC="/fake/hipcc")

    assert result.returncode == 0, result.stderr
    assert _reported(result, "DEVICES") == ["cpu", "amd_gpu_gfx10-3-generic",
                                            "amd_gpu_gfx11-generic"]
