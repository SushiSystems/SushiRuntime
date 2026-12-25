# test_sycl_toolchains.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests what each SYCL toolchain gives the targets of the tree and the installed package.

See cli/README.md.
"""

import shutil
import subprocess

from pathlib import Path

import pytest

from sushicore.cmake_modules import K_CMAKE_MODULES

pytestmark = pytest.mark.medium

K_CMAKE = Path(__file__).resolve().parents[2] / "cmake"

K_COMPILERS = {"intel-llvm": "clang++", "adaptivecpp": "acpp", "oneapi": "icpx",
               "sushisycl": "clang++"}

#: The packages find_package() finds. Each command keeps what it was called with.
K_RECORD = ("function(add_sycl_to_target)\n"
            '    set_property(GLOBAL APPEND PROPERTY SYCL_CALLS "${ARGV}")\n'
            "endfunction()\n")
K_PACKAGES = {
    "AdaptiveCpp": K_RECORD + 'set_property(GLOBAL PROPERTY FOUND_WITH "${ACPP_TARGETS}")\n',
    "IntelSYCL": K_RECORD + "add_library(IntelSYCL::SYCL_CXX INTERFACE IMPORTED)\n",
    "SushiSYCL": (K_RECORD + "add_library(SushiSYCL::SushiSYCL SHARED IMPORTED)\n"
                  "set_target_properties(SushiSYCL::SushiSYCL PROPERTIES\n"
                  "    IMPORTED_LOCATION /sushisycl/bin/sushisycl.dll)\n"
                  "add_executable(SushiSYCL::Compiler IMPORTED)\n"),
}

K_REPORT = """
function(report name)
    message(STATUS "REPORT ${name}=${ARGN}")
endfunction()
function(report_target target property)
    get_target_property(value ${target} ${property})
    report("${target}.${property}" ${value})
endfunction()
"""

#: The configure of the checkout from the GPU backends to the package, as CMakeLists.txt orders it.
K_TREE = """
include("${SR_CMAKE}/gpu/GpuBackend.cmake")
include("${SR_CMAKE}/gpu/DetectGpu.cmake")
sushiruntime_gpu_finalize()
sushiruntime_sycl_configure()
sushiruntime_sycl_write_package("${CMAKE_SOURCE_DIR}/package")

get_property(found_with GLOBAL PROPERTY FOUND_WITH)
report(found_with ${found_with})
report(devices ${SR_GPU_DEVICES})
report(sushisycl ${SUSHISYCL_TARGETS})
report(needs_cuda ${SR_GPU_PACKAGE_NEEDS_CUDA})
report_target(sushiruntime_gpu_offload INTERFACE_COMPILE_OPTIONS)
report_target(sushiruntime_gpu_offload INTERFACE_LINK_OPTIONS)
"""

K_CONSUMER = """
include("${CMAKE_SOURCE_DIR}/package/SushiRuntimeSycl.cmake")
report(toolchain ${SushiRuntime_SYCL_TOOLCHAIN})
get_property(packages GLOBAL PROPERTY SUSHI_SYCL_PACKAGES)
get_property(devices_of GLOBAL PROPERTY SUSHI_SYCL_DEVICES_OF)
report(packages ${packages})
report(devices_of ${devices_of})
report(sushisycl ${SUSHISYCL_TARGETS})
add_library(consumer INTERFACE)
add_sycl_to_target(TARGET consumer)
report(provided ON)
"""

class Tree:
    """A project of a few targets configured with one toolchain, and what it reported."""

    def __init__(self, folder: Path) -> None:
        """Binds the project to *folder*, with the packages and a compiler's headers and library."""
        self._folder = folder
        for name, text in K_PACKAGES.items():
            package = folder / "prefix" / "lib" / "cmake" / name
            package.mkdir(parents=True)
            (package / f"{name}Config.cmake").write_text(text, encoding="utf-8")
        self.compiler_root = folder / "compiler"
        headers = self.compiler_root / "include" / "sycl"
        headers.mkdir(parents=True)
        (headers / "sycl.hpp").write_text("", encoding="utf-8")

    def configure(self, body: str, toolchain: str, **cache: str) -> subprocess.CompletedProcess:
        """Runs *body* after the selection of *toolchain*, with *cache* entries."""
        return self._run('include("${SR_CMAKE}/Sycl.cmake")\n', body, toolchain,
                         **{"SUSHI_SYCL_TOOLCHAIN": toolchain, **cache})

    def consume(self, toolchain: str, **cache: str) -> dict[str, str]:
        """Returns what a consumer of the package K_TREE wrote reports, in a tree of its own."""
        shutil.rmtree(self._folder / "build", ignore_errors=True)
        return _reported(self._run("", K_CONSUMER, toolchain, **cache))

    def report(self, body: str, toolchain: str, **cache: str) -> dict[str, str]:
        """Returns every value *body* reported, by its name."""
        return _reported(self.configure(body, toolchain, **cache))

    def _run(self, selection: str, body: str, toolchain: str,
             **cache: str) -> subprocess.CompletedProcess:
        """Configures a project of *selection* and *body* with the compiler of *toolchain*.

        The project enables no language, so CMake refuses to generate its programs and the exit
        code says nothing about the configure before it.
        """
        cmake = shutil.which("cmake")
        if cmake is None:
            pytest.skip("no cmake on PATH")
        compiler = self.compiler_root / "bin" / K_COMPILERS[toolchain]
        (self._folder / "CMakeLists.txt").write_text(
            "cmake_minimum_required(VERSION 3.29)\n"
            f'set(SR_CMAKE "{K_CMAKE.as_posix()}")\n'
            f'set(CMAKE_CXX_COMPILER "{compiler.as_posix()}")\n'
            f'include("{K_CMAKE_MODULES.as_posix()}/SushiSyclTarget.cmake")\n'
            + selection + "project(toolchain NONE)\n"
            # The two settings keep find_program off the host's search paths; see cli/README.md.
            "set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH FALSE)\n"
            "set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH FALSE)\n"
            + K_REPORT + body, encoding="utf-8")
        # On Linux the configure adds the GCC of the machine to every target unless this is empty.
        arguments = [cmake, "-S", str(self._folder), "-B", str(self._folder / "build"),
                     f"-DCMAKE_PREFIX_PATH={(self._folder / 'prefix').as_posix()}",
                     "-DSR_GCC_TOOLCHAIN="]
        arguments += [f"-D{name}={value}" for name, value in cache.items()]
        return subprocess.run(arguments, capture_output=True, text=True, check=False)


def _reported(result: subprocess.CompletedProcess) -> dict[str, str]:
    """Returns the values of the REPORT lines of *result*, an unset one as an empty text."""
    values = {}
    for line in result.stdout.splitlines():
        if "REPORT " in line:
            name, _, value = line.split("REPORT ", 1)[1].partition("=")
            values[name] = "" if value.endswith("NOTFOUND") else value
    assert values, result.stderr
    return values


@pytest.fixture
def tree(tmp_path: Path) -> Tree:
    """Returns a project in a temporary folder."""
    return Tree(tmp_path)


K_BOTH_GPUS = {"SR_GPU_BACKEND": "cuda;rocm", "SR_CUDA_ARCH": "61;86", "SR_AMD_ARCH": "gfx1036",
               "SR_NVCC": "/no/cuda/bin/nvcc"}


@pytest.mark.parametrize("toolchain", ["intel-llvm", "oneapi"])
def test_the_devices_reach_dpcpp_as_options_of_the_interface_target(tree, toolchain):
    """A consumer that links the target compiles its kernels for the same devices."""
    values = tree.report(K_TREE, toolchain, **K_BOTH_GPUS)

    expected = "-fsycl-targets=spir64,nvidia_gpu_sm_61,nvidia_gpu_sm_86,amd_gpu_gfx1036"
    assert values["sushiruntime_gpu_offload.INTERFACE_COMPILE_OPTIONS"] == expected
    assert values["sushiruntime_gpu_offload.INTERFACE_LINK_OPTIONS"] == expected


def test_adaptivecpp_is_found_after_the_devices_are_stated(tree):
    """Its package reads them once, when it is found; the first configure compiled for none."""
    values = tree.report(K_TREE, "adaptivecpp", **K_BOTH_GPUS)

    assert values["found_with"] == "generic;cuda:sm_61,sm_86;hip:gfx1036"


@pytest.mark.parametrize("cache, compiled", [
    (K_BOTH_GPUS, "nvidia_gpu_sm_61;nvidia_gpu_sm_86;amd_gpu_gfx1036;host"),
    ({"SR_GPU_BACKEND": "cpu"}, "host"),
    ({"SR_GPU_BACKEND": "intel"}, "spir64;host"),
])
def test_sushisycl_compiles_for_the_cpu_and_the_gpus_of_the_build(tree, cache, compiled):
    """SPIR-V is there for an Intel GPU alone; the CPU is host."""
    assert tree.report(K_TREE, "sushisycl", **cache)["sushisycl"] == compiled


def test_an_intel_device_compiled_ahead_keeps_its_option_in_one_word(tree):
    """The driver hands the text after the backend's name on as it is."""
    values = tree.report(K_TREE, "intel-llvm", SR_GPU_BACKEND="intel", SR_INTEL_GPU_DEVICE="pvc")

    assert values["sushiruntime_gpu_offload.INTERFACE_LINK_OPTIONS"] == (
        "-fsycl-targets=spir64,spir64_gen;-Xsycl-target-backend=spir64_gen;-device pvc")


@pytest.mark.parametrize("toolchain, amd", [
    ("intel-llvm", "amdgcn-amd-amdhsa"),
    ("sushisycl", "amd_gpu_gfx1036"),
])
def test_separate_device_libraries_change_the_target_of_dpcpp_alone(tree, toolchain, amd):
    """The bare triple and its options are words of DPC++'s driver."""
    values = tree.report(K_TREE, toolchain, SR_GPU_BACKEND="rocm", SR_AMD_ARCH="gfx1036",
                         SR_ROCM_DEVICE_LIBS="/rocm/bitcode")

    assert values["devices"] == f"cpu;{amd}"


@pytest.mark.parametrize("toolchain, needed", [
    ("intel-llvm", "TRUE"), ("oneapi", "TRUE"), ("adaptivecpp", "FALSE"), ("sushisycl", "FALSE"),
])
def test_the_package_asks_for_cuda_where_its_options_do(tree, toolchain, needed):
    """A consumer without a CUDA toolkit can use a package whose options name none."""
    assert tree.report(K_TREE, toolchain, **K_BOTH_GPUS)["needs_cuda"] == needed


@pytest.mark.parametrize("toolchain", sorted(K_COMPILERS))
def test_the_package_registers_its_toolchain_and_its_devices(tree, toolchain):
    """sushicore's modules read both, so they name no package."""
    tree.report(K_TREE, toolchain, **K_BOTH_GPUS)

    values = tree.consume(toolchain)

    assert values["toolchain"] == toolchain
    assert values["packages"] == f"SushiRuntime={toolchain}"
    assert values["devices_of"] == "SushiRuntime::gpu_offload"
    assert values["provided"] == "ON"


@pytest.mark.parametrize("stated, compiled", [
    ({}, "nvidia_gpu_sm_61;nvidia_gpu_sm_86;amd_gpu_gfx1036;host"),
    ({"SUSHISYCL_TARGETS": "host"}, "host"),
])
def test_a_consumer_of_sushisycl_compiles_for_the_devices_of_the_library(tree, stated, compiled):
    """A kernel compiled for fewer devices than the library is missing on the others."""
    tree.report(K_TREE, "sushisycl", **K_BOTH_GPUS)

    assert tree.consume("sushisycl", **stated)["sushisycl"] == compiled
