# Sycl.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Sycl.cmake — picks the SYCL toolchain and provides it.
#
# SushiRuntime is compiler-agnostic SYCL 2020. cmake/sycl/Toolchains.cmake lists the toolchains and
# states what the file of each answers; this file includes the one SR_SYCL_TOOLCHAIN names.
#
# This file has two phases because project() sits between them:
#   * on include (BEFORE project): the selection, the default compiler and what CMake's compiler
#     probe needs.
#   * sushiruntime_sycl_configure() (AFTER project): IntelSYCL::SYCL_CXX and add_sycl_to_target(),
#     and the clang --gcc-toolchain pin.
# GPU offload target selection is the GPU backend's job (cmake/gpu/), and which units compile
# for the device is cmake/SushiRuntimeSyclTarget.cmake's; neither lives here.

include("${CMAKE_CURRENT_LIST_DIR}/sycl/Toolchains.cmake")

# --- Phase 1 (pre-project): toolchain selection --------------------------------

# Whether the caller stated a toolchain, asked before the default below plants the entry. On a
# reconfigure the entry of the previous run says the same: the toolchain was settled then.
if(DEFINED CACHE{SR_SYCL_TOOLCHAIN})
    set(_sr_toolchain_stated TRUE)
else()
    set(_sr_toolchain_stated FALSE)
endif()

set(_sr_toolchain_doc "SYCL toolchain: intel-llvm (primary), adaptivecpp, oneapi or sushisycl")
set(SR_SYCL_TOOLCHAIN "intel-llvm" CACHE STRING "${_sr_toolchain_doc}")
set_property(CACHE SR_SYCL_TOOLCHAIN PROPERTY STRINGS ${SR_SYCL_TOOLCHAINS})

# A pinned compiler names the toolchain when the caller left the default, so an icpx or an acpp
# invocation needs no second option.
if(NOT _sr_toolchain_stated AND CMAKE_CXX_COMPILER)
    sushiruntime_sycl_toolchain_of(_sr_compiler_toolchain "${CMAKE_CXX_COMPILER}")
    if(_sr_compiler_toolchain)
        set(SR_SYCL_TOOLCHAIN "${_sr_compiler_toolchain}" CACHE STRING "${_sr_toolchain_doc}" FORCE)
    endif()
    unset(_sr_compiler_toolchain)
endif()

if(NOT SR_SYCL_TOOLCHAIN IN_LIST SR_SYCL_TOOLCHAINS)
    list(JOIN SR_SYCL_TOOLCHAINS ", " _sr_toolchain_names)
    message(FATAL_ERROR "Unknown SR_SYCL_TOOLCHAIN='${SR_SYCL_TOOLCHAIN}'. "
                        "Use one of ${_sr_toolchain_names}.")
endif()

# A stated toolchain is obeyed, so a compiler of another one is a mismatch. Obeying it fails later,
# inside find_package or a device pass, with a message that names neither of the two values.
if(_sr_toolchain_stated AND CMAKE_CXX_COMPILER
   AND NOT CMAKE_CXX_COMPILER MATCHES "${SR_SYCL_COMPILERS_${SR_SYCL_TOOLCHAIN}}")
    sushiruntime_sycl_toolchain_of(_sr_compiler_toolchain "${CMAKE_CXX_COMPILER}")
    if(_sr_compiler_toolchain)
        message(WARNING
            "SR_SYCL_TOOLCHAIN=${SR_SYCL_TOOLCHAIN} was requested, but "
            "CMAKE_CXX_COMPILER is '${CMAKE_CXX_COMPILER}', which is the compiler "
            "for ${_sr_compiler_toolchain}. The request is being honoured -- pass a "
            "matching compiler, or drop SR_SYCL_TOOLCHAIN to have it inferred.")
    endif()
    unset(_sr_compiler_toolchain)
endif()

# The two files of the toolchain: what this tree asks of it, and what a consumer needs as well.
set(_sr_toolchain_file "${SR_SYCL_FILE_${SR_SYCL_TOOLCHAIN}}")
set(SR_SYCL_PACKAGE_FILE "${CMAKE_CURRENT_LIST_DIR}/sycl/package/${_sr_toolchain_file}.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/sycl/${_sr_toolchain_file}.cmake")

if(NOT DEFINED CMAKE_CXX_COMPILER OR CMAKE_CXX_COMPILER STREQUAL "")
    sushiruntime_sycl_toolchain_find_compiler(_sr_compiler)
    if(_sr_compiler)
        set(CMAKE_CXX_COMPILER "${_sr_compiler}" CACHE FILEPATH "CXX compiler")
    endif()
    unset(_sr_compiler)
endif()

sushiruntime_sycl_toolchain_prepare_project()

# --- Phase 2 (post-project): the SYCL package and the host's standard library --------------
#
# A macro (not a function) so the variables of a found package and the --gcc-toolchain options land
# in the caller's scope.
macro(sushiruntime_sycl_configure)
    include("${SR_SYCL_PACKAGE_FILE}")
    sushiruntime_sycl_toolchain_configure()

    # Every toolchain compiles with a clang, whose C++ standard library follows the active GCC
    # install on Linux. The --gcc-toolchain prefix keeps the header search of the host and of the
    # device on one libstdc++. SR_GCC_TOOLCHAIN is the install *prefix*; the default /usr fits
    # standard Linux distros, and an empty one leaves it to clang's own discovery.
    if(NOT WIN32)
        set(SR_GCC_TOOLCHAIN "/usr" CACHE STRING
            "GCC install prefix for clang --gcc-toolchain (empty to disable)")
        if(SR_GCC_TOOLCHAIN)
            add_compile_options(--gcc-toolchain=${SR_GCC_TOOLCHAIN})
            add_link_options(--gcc-toolchain=${SR_GCC_TOOLCHAIN})
        endif()
    endif()
endmacro()

# sushiruntime_sycl_write_package(<folder>)
#   Writes the two files that give a consumer the toolchain of this build: SushiRuntimeSycl.cmake,
#   which the package config includes, and SushiRuntimeSyclToolchain.cmake, which it includes.
#   Call it after sushiruntime_gpu_finalize(), which settles the devices.
function(sushiruntime_sycl_write_package folder)
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/SushiRuntimeSycl.cmake.in"
        "${folder}/SushiRuntimeSycl.cmake" @ONLY)
    configure_file("${SR_SYCL_PACKAGE_FILE}"
        "${folder}/SushiRuntimeSyclToolchain.cmake" COPYONLY)
endfunction()
