# IntelLlvm.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/package/IntelLlvm.cmake — intel/llvm for this tree and, installed as
# SushiRuntimeSyclToolchain.cmake, for a consumer. clang++ -fsycl has no CMake package, so
# add_sycl_to_target() does nothing and IntelSYCL::SYCL_CXX carries the SYCL headers.

if(NOT TARGET IntelSYCL::SYCL_CXX)
    add_library(IntelSYCL::SYCL_CXX INTERFACE IMPORTED GLOBAL)
endif()

# SushiRuntime_SYCL_INCLUDE_DIR: the folder of <sycl/sycl.hpp>, beside the compiler. -fsycl puts it
# on the search path; a unit without -fsycl finds it through the target, whose include directories
# are system ones because the target is imported.
set(SushiRuntime_SYCL_INCLUDE_DIR "")
get_filename_component(_sr_sycl_bin "${CMAKE_CXX_COMPILER}" DIRECTORY)
get_filename_component(_sr_sycl_root "${_sr_sycl_bin}" DIRECTORY)
if(EXISTS "${_sr_sycl_root}/include/sycl/sycl.hpp")
    set(SushiRuntime_SYCL_INCLUDE_DIR "${_sr_sycl_root}/include")
    set_property(TARGET IntelSYCL::SYCL_CXX APPEND PROPERTY
        INTERFACE_INCLUDE_DIRECTORIES "${SushiRuntime_SYCL_INCLUDE_DIR}")
endif()
unset(_sr_sycl_bin)
unset(_sr_sycl_root)

if(NOT COMMAND add_sycl_to_target)
    function(add_sycl_to_target)
    endfunction()
endif()
