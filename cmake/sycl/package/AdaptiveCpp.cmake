# AdaptiveCpp.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/package/AdaptiveCpp.cmake — AdaptiveCpp for this tree and, installed as
# SushiRuntimeSyclToolchain.cmake, for a consumer. Its package provides add_sycl_to_target(); the
# acpp driver finds the headers and the library, so IntelSYCL::SYCL_CXX is empty.

find_package(AdaptiveCpp REQUIRED)
if(NOT TARGET IntelSYCL::SYCL_CXX)
    add_library(IntelSYCL::SYCL_CXX INTERFACE IMPORTED GLOBAL)
endif()
