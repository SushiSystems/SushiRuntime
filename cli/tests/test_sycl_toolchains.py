# test_sycl_toolchains.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Tests what each SYCL toolchain gives the targets of the tree and the installed package.

See cli/README.md.
"""

import re
import shutil
import subprocess
import sys

from pathlib import Path

import pytest

from sushicore.cmake_modules import K_CMAKE_MODULES
from sushiruntime.config import TOOLCHAINS

pytestmark = pytest.mark.medium

K_CMAKE = Path(__file__).resolve().parents[2] / "cmake"

K_COMPILERS = {"intel-llvm": "clang++", "adaptivecpp": "acpp", "oneapi": "icpx",
               "sushisycl": "clang++"}

#: The library of the SYCL runtime a host program links, as each system names it.
K_HOST_LIBRARY = "sycl.lib" if sys.platform == "win32" else "libsycl.so"

#: The packages find_package() finds. Each command keeps what it was called with.
K_RECORD = ("function(add_sycl_to_target)\n"
            '    set_property(GLOBAL APPEND PROPERTY SYCL_CALLS "${ARGV}")\n'
            "endfunction()\n")
K_PACKAGES = {
    "AdaptiveCpp": K_RECORD,
    "IntelSYCL": K_RECORD + "add_library(IntelSYCL::SYCL_CXX INTERFACE IMPORTED)\n",
    "SushiSYCL": (K_RECORD + "add_library(SushiSYCL::SushiSYCL SHARED IMPORTED)\n"
                  "set_target_properties(SushiSYCL::SushiSYCL PROPERTIES\n"
                  "    IMPORTED_LOCATION /sushisycl/bin/sushisycl.dll)\n"
                  "add_executable(SushiSYCL::Compiler IMPORTED)\n"),
}

#: SushiCore's own SYCL module, with stated link jobs in place of ones read off the machine.
K_SUSHICORE = f"""
set(SUSHI_SYCL_DEVICE_LINK_JOBS 4)
include("{K_CMAKE_MODULES.as_posix()}/SushiSyclTarget.cmake")
"""

K_REPORT = """
function(report name)
    message(STATUS "REPORT ${name}=${ARGN}")
endfunction()
function(report_target target property)
    get_target_property(value ${target} ${property})
    report("${target}.${property}" ${value})
endfunction()
"""

K_TREE = """
sushiruntime_sycl_configure()
include("${SR_CMAKE}/gpu/GpuBackend.cmake")
include("${SR_CMAKE}/gpu/DetectGpu.cmake")
sushiruntime_gpu_finalize()
include("${SR_CMAKE}/SushiRuntimeSyclTarget.cmake")

add_executable(device main.cpp kernel.cpp)
sushiruntime_apply_sycl(device SOURCES main.cpp kernel.cpp DEVICE_SOURCES kernel.cpp)
add_executable(host main.cpp)
sushiruntime_apply_sycl(host HOST_HEADERS)
add_library(shared SHARED main.cpp)
sushiruntime_apply_sycl(shared DEVICE_LINK)

get_property(calls GLOBAL PROPERTY SYCL_CALLS)
get_source_file_property(kernel_options kernel.cpp COMPILE_OPTIONS)
report(calls ${calls})
report(kernel.options ${kernel_options})
report(per_source ${SR_SYCL_PER_SOURCE})
report(acpp ${ACPP_TARGETS})
report(sushisycl ${SUSHISYCL_TARGETS})
report_target(sushiruntime_gpu_offload INTERFACE_COMPILE_OPTIONS)
report_target(sushiruntime_gpu_offload INTERFACE_LINK_OPTIONS)
foreach(target IN ITEMS device host shared)
    report_target(${target} COMPILE_OPTIONS)
    report_target(${target} LINK_OPTIONS)
    report_target(${target} LINK_LIBRARIES)
endforeach()
"""

#: Every name the file of a toolchain answers to, as sycl/Toolchains.cmake lists them.
K_CONTRACT = """
foreach(name IN ITEMS find_compiler prepare_project configure publish_devices apply runtime_folder)
    if(NOT COMMAND sushiruntime_sycl_toolchain_${name})
        list(APPEND missing ${name})
    endif()
endforeach()
foreach(name IN ITEMS TAKES_DRIVER_OPTIONS RUNTIME_PATTERNS OPTIONAL_LIBRARIES QUARANTINED_TESTS)
    if(NOT DEFINED SR_SYCL_${name})
        list(APPEND missing ${name})
    endif()
endforeach()
report(missing ${missing})
"""

K_PACKAGE = K_TREE + """
sushiruntime_sycl_toolchain_runtime_folder(folder)
report(runtime_folder ${folder})
report(needs_cuda ${SR_GPU_PACKAGE_NEEDS_CUDA})
sushiruntime_sycl_write_package("${CMAKE_SOURCE_DIR}/package")
"""

K_CONSUMER = """
include("${CMAKE_SOURCE_DIR}/package/SushiRuntimeSycl.cmake")
report(toolchain ${SushiRuntime_SYCL_TOOLCHAIN})
report(sushisycl ${SUSHISYCL_TARGETS})
report_target(IntelSYCL::SYCL_CXX INTERFACE_INCLUDE_DIRECTORIES)
report_target(IntelSYCL::SYCL_CXX INTERFACE_LINK_LIBRARIES)
report_target(IntelSYCL::SYCL_CXX IMPORTED_GLOBAL)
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
        self._headers = headers
        self.host_library = self.compiler_root / "lib" / K_HOST_LIBRARY
        self.host_library.parent.mkdir()
        self.host_library.write_text("", encoding="utf-8")
        for source in ("main.cpp", "kernel.cpp"):
            (folder / source).write_text("", encoding="utf-8")

    def remove_compiler_headers(self) -> None:
        """Leaves the compiler without <sycl/sycl.hpp> beside it."""
        (self._headers / "sycl.hpp").unlink()

    def configure(self, body: str, toolchain: str, **cache: str) -> subprocess.CompletedProcess:
        """Runs *body* after the selection of *toolchain*, with *cache* entries."""
        return self._run('include("${SR_CMAKE}/Sycl.cmake")\n', body, toolchain,
                         **{"SR_SYCL_TOOLCHAIN": toolchain, **cache})

    def consume(self, toolchain: str, **cache: str) -> dict[str, str]:
        """Returns what a consumer of the package K_PACKAGE wrote reports, in a tree of its own."""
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
            + selection + "project(toolchain NONE)\n"
            # The two settings keep find_program off the host's search paths; see cli/README.md.
            "set(CMAKE_FIND_USE_SYSTEM_ENVIRONMENT_PATH FALSE)\n"
            "set(CMAKE_FIND_USE_CMAKE_SYSTEM_PATH FALSE)\n"
            + K_SUSHICORE + K_REPORT + body, encoding="utf-8")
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
K_TRIPLES = "-fsycl-targets=spir64,nvidia_gpu_sm_61,nvidia_gpu_sm_86,amd_gpu_gfx1036"
K_LINK = f"{K_TRIPLES};-O3;-fsycl-max-parallel-link-jobs=4"
#: The device link of an AMD GPU refuses the linker CMake names on Windows.
K_LINK += ";-fuse-ld=lld" if sys.platform == "win32" else ""


def test_the_build_declares_the_toolchains_of_the_command():
    """`sr toolchain` could otherwise select a name the configure refuses."""
    text = (K_CMAKE / "sycl" / "Toolchains.cmake").read_text(encoding="utf-8")

    declared = re.findall(r"^sushiruntime_sycl_declare_toolchain\((\S+)", text, re.MULTILINE)

    assert sorted(declared) == sorted(TOOLCHAINS)


@pytest.mark.parametrize("toolchain", TOOLCHAINS)
def test_the_file_of_a_toolchain_answers_everything_the_build_asks(tree, toolchain):
    """A file that leaves an answer out would fail where it is asked for, on one toolchain."""
    assert tree.report(K_CONTRACT, toolchain) == {"missing": ""}


def test_an_unknown_toolchain_is_refused_with_the_known_ones(tree):
    """The answer to a typo is the list."""
    result = tree.configure("", "intel-llvm", SR_SYCL_TOOLCHAIN="dpcpp")

    assert result.returncode != 0
    assert all(name in result.stderr for name in ("dpcpp", *TOOLCHAINS))


def test_intel_llvm_gives_the_device_pass_to_the_kernel_unit_alone(tree):
    """A host unit with -fsycl compiles once more for every device."""
    values = tree.report(K_TREE, "intel-llvm", **K_BOTH_GPUS)

    assert values["per_source"] == "ON"
    assert values["kernel.options"] == f"-fsycl;{K_TRIPLES};-Xarch_device;-O3"
    assert values["device.COMPILE_OPTIONS"] == ""
    assert values["device.LINK_OPTIONS"] == f"-fsycl;{K_LINK}"
    assert values["shared.LINK_OPTIONS"] == f"-fsycl;{K_LINK}"


def test_intel_llvm_links_a_host_program_with_the_runtime_and_no_device_code(tree):
    """A device link of a program without a kernel costs seconds and links nothing."""
    values = tree.report(K_TREE, "intel-llvm", **K_BOTH_GPUS)

    assert values["host.LINK_OPTIONS"] == ""
    assert values["host.LINK_LIBRARIES"] == tree.host_library.as_posix()


def test_intel_llvm_without_its_headers_gives_every_unit_the_device_pass(tree):
    """A unit without -fsycl could not find <sycl/sycl.hpp> there."""
    tree.remove_compiler_headers()

    values = tree.report(K_TREE, "intel-llvm", **K_BOTH_GPUS)

    assert values["per_source"] == "OFF"
    assert values["host.COMPILE_OPTIONS"] == f"-fsycl;{K_TRIPLES};SHELL:-Xarch_device -O3"


def test_oneapi_registers_the_target_and_adds_the_devices(tree):
    """Its package carries -fsycl, so the options are the devices and the optimisation."""
    values = tree.report(K_TREE, "oneapi", **K_BOTH_GPUS)

    assert values["calls"] == "TARGET;device;SOURCES;main.cpp;kernel.cpp"
    assert values["device.COMPILE_OPTIONS"] == f"{K_TRIPLES};SHELL:-Xarch_device -O3"
    assert values["device.LINK_OPTIONS"] == K_LINK


def test_adaptivecpp_lists_the_architectures_of_a_vendor_in_one_target(tree):
    """acpp refuses a backend named twice."""
    values = tree.report(K_TREE, "adaptivecpp", **K_BOTH_GPUS)

    assert values["acpp"] == "generic;cuda:sm_61,sm_86;hip:gfx1036"
    assert values["calls"] == "TARGET;device;SOURCES;main.cpp;kernel.cpp"
    assert values["device.COMPILE_OPTIONS"] + values["device.LINK_OPTIONS"] == ""


def test_adaptivecpp_follows_the_gpus_of_the_next_configure(tree):
    """The first answer stayed in the cache and outlived the architectures it came from."""
    tree.report(K_TREE, "adaptivecpp", **K_BOTH_GPUS)
    values = tree.report(K_TREE, "adaptivecpp", **{**K_BOTH_GPUS, "SR_GPU_BACKEND": "cpu"})

    assert values["acpp"] == "generic"


def test_adaptivecpp_keeps_the_targets_a_caller_states(tree):
    """A preset's targets win over the detected GPUs, on the second configure too."""
    stated = {**K_BOTH_GPUS, "ACPP_TARGETS": "omp"}
    tree.report(K_TREE, "adaptivecpp", **stated)

    assert tree.report(K_TREE, "adaptivecpp", **K_BOTH_GPUS)["acpp"] == "omp"


def test_adaptivecpp_says_that_it_leaves_an_intel_device_unused(tree):
    """The build would look like an ahead-of-time one otherwise."""
    result = tree.configure(K_TREE, "adaptivecpp", SR_GPU_BACKEND="intel",
                            SR_INTEL_GPU_DEVICE="pvc")

    assert "SR_INTEL_GPU_DEVICE=pvc unused" in " ".join(result.stderr.split())


def test_sushisycl_compiles_the_kernel_unit_and_links_nothing_for_a_device(tree):
    """The images are in the objects, so a device link would be time for nothing."""
    values = tree.report(K_TREE, "sushisycl", **K_BOTH_GPUS)

    assert values["calls"] == "TARGET;device;SOURCES;kernel.cpp"
    assert values["sushisycl"] == "nvidia_gpu_sm_61;nvidia_gpu_sm_86;amd_gpu_gfx1036;host"
    assert values["device.LINK_OPTIONS"] + values["shared.LINK_OPTIONS"] == ""


@pytest.mark.parametrize("toolchain, amd", [
    ("intel-llvm", "amdgcn-amd-amdhsa"),
    ("sushisycl", "amd_gpu_gfx1036"),
])
def test_separate_device_libraries_change_the_target_of_dpcpp_alone(tree, toolchain, amd):
    """The bare triple and its options are words of DPC++'s driver."""
    values = tree.report(K_TREE + "report(triples ${SR_GPU_CLANG_TRIPLES})\n", toolchain,
                         SR_GPU_BACKEND="rocm", SR_AMD_ARCH="gfx1036",
                         SR_ROCM_DEVICE_LIBS="/rocm/bitcode")

    assert values["triples"] == f"spir64;{amd}"


@pytest.mark.parametrize("toolchain, needed", [
    ("intel-llvm", "TRUE"), ("oneapi", "TRUE"), ("adaptivecpp", "FALSE"), ("sushisycl", "FALSE"),
])
def test_the_package_asks_for_cuda_where_its_options_do(tree, toolchain, needed):
    """A consumer without a CUDA toolkit can use a package whose options name none."""
    assert tree.report(K_PACKAGE, toolchain, **K_BOTH_GPUS)["needs_cuda"] == needed


def test_the_runtime_of_sushisycl_lies_in_its_own_package(tree):
    """The libraries beside its host compiler are DPC++'s."""
    values = tree.report(K_PACKAGE, "sushisycl", **K_BOTH_GPUS)

    assert values["runtime_folder"] == "/sushisycl/bin"


@pytest.mark.parametrize("toolchain, link", [
    ("intel-llvm", ""), ("adaptivecpp", ""), ("oneapi", ""),
    ("sushisycl", "SushiSYCL::SushiSYCL"),
])
def test_a_consumer_gets_the_target_and_the_command_of_the_toolchain(tree, toolchain, link):
    """The installed files give what the tree itself was given."""
    tree.report(K_PACKAGE, toolchain, **K_BOTH_GPUS)

    values = tree.consume(toolchain)

    assert values["toolchain"] == toolchain
    assert values["IntelSYCL::SYCL_CXX.IMPORTED_GLOBAL"] == "TRUE"
    assert values["IntelSYCL::SYCL_CXX.INTERFACE_LINK_LIBRARIES"] == link
    assert values["provided"] == "ON"


def test_a_consumer_of_intel_llvm_finds_the_headers_of_its_own_compiler(tree):
    """The build machine's folder is no part of the package."""
    tree.report(K_PACKAGE, "intel-llvm", **K_BOTH_GPUS)

    values = tree.consume("intel-llvm")

    assert values["IntelSYCL::SYCL_CXX.INTERFACE_INCLUDE_DIRECTORIES"] == (
        tree.compiler_root / "include").as_posix()


@pytest.mark.parametrize("stated, compiled", [
    ({}, "nvidia_gpu_sm_61;nvidia_gpu_sm_86;amd_gpu_gfx1036;host"),
    ({"SUSHISYCL_TARGETS": "host"}, "host"),
])
def test_a_consumer_of_sushisycl_compiles_for_the_devices_of_the_library(tree, stated, compiled):
    """A kernel compiled for fewer devices than the library is missing on the others."""
    tree.report(K_PACKAGE, "sushisycl", **K_BOTH_GPUS)

    assert tree.consume("sushisycl", **stated)["sushisycl"] == compiled
