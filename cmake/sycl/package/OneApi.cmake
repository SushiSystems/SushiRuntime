# OneApi.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/package/OneApi.cmake — Intel oneAPI for this tree and, installed as
# SushiRuntimeSyclToolchain.cmake, for a consumer. Its package provides add_sycl_to_target() and
# IntelSYCL::SYCL_CXX.

if(NOT TARGET IntelSYCL::SYCL_CXX)
    find_package(IntelSYCL REQUIRED)
endif()
if(NOT TARGET IntelSYCL::SYCL_CXX)
    message(FATAL_ERROR "find_package(IntelSYCL) did not define IntelSYCL::SYCL_CXX")
endif()
# An imported target is visible only in the folder that created it, and the subdirectories of a
# project link it and call add_sycl_to_target() from their own.
set_target_properties(IntelSYCL::SYCL_CXX PROPERTIES IMPORTED_GLOBAL TRUE)
