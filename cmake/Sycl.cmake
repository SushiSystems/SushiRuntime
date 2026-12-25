# Sycl.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Sycl.cmake — the SYCL toolchain of this build and of its package.
#
# SushiRuntime is SYCL 2020 for any compiler of sushicore's table. SUSHI_SYCL_TOOLCHAIN names the
# toolchain, and everything one of them does its own way is in sushicore's cmake/sycl_toolchains/.
#
# This file has two phases because project() sits between them:
#   * on include (BEFORE project): the toolchain, its compiler and what CMake's compiler probe needs.
#   * sushiruntime_sycl_configure() (AFTER project and sushiruntime_gpu_finalize()):
#     IntelSYCL::SYCL_CXX and add_sycl_to_target(), and the clang --gcc-toolchain pin.
# Which devices the kernels are compiled for is the GPU backend's job (cmake/gpu/).

sushi_sycl_select_toolchain()

# A macro (not a function) so the variables of a found package and the --gcc-toolchain options land
# in the caller's scope.
macro(sushiruntime_sycl_configure)
    sushi_sycl_load_package()

    sushi_sycl_per_source(_sr_per_source)
    if(_sr_per_source AND CMAKE_CXX_FLAGS MATCHES "(^| )-fsycl( |$)")
        message(WARNING
            "CMAKE_CXX_FLAGS holds -fsycl, so every unit of this tree takes the device pass. "
            "SushiRuntime gives -fsycl to the units that instantiate a kernel; drop it from "
            "CMAKE_CXX_FLAGS.")
    endif()
    unset(_sr_per_source)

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
    sushi_sycl_package_file(package_file)
    configure_file("${package_file}" "${folder}/SushiRuntimeSyclToolchain.cmake" COPYONLY)
endfunction()
