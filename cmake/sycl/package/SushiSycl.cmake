# SushiSycl.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/package/SushiSycl.cmake — SushiSYCL for this tree and, installed as
# SushiRuntimeSyclToolchain.cmake, for a consumer. Its package provides add_sycl_to_target(), and
# IntelSYCL::SYCL_CXX carries its headers and its library.

if(NOT TARGET SushiSYCL::SushiSYCL)
    find_package(SushiSYCL CONFIG REQUIRED)
endif()
if(NOT TARGET SushiSYCL::Compiler)
    message(FATAL_ERROR
        "The SushiSYCL package in ${SushiSYCL_DIR} holds no sushisycl++. Build it with its "
        "applications.")
endif()
# An imported target is visible only in the folder that created it, and the subdirectories of a
# project link it and call add_sycl_to_target() from their own.
set_target_properties(SushiSYCL::SushiSYCL SushiSYCL::Compiler PROPERTIES IMPORTED_GLOBAL TRUE)
if(NOT TARGET IntelSYCL::SYCL_CXX)
    add_library(IntelSYCL::SYCL_CXX INTERFACE IMPORTED GLOBAL)
    set_property(TARGET IntelSYCL::SYCL_CXX PROPERTY
        INTERFACE_LINK_LIBRARIES SushiSYCL::SushiSYCL)
endif()
# A consumer compiles its kernels for the devices the library was built for, unless it names some.
if(NOT SUSHISYCL_TARGETS AND SushiRuntime_SYCL_DEVICES)
    set(SUSHISYCL_TARGETS "${SushiRuntime_SYCL_DEVICES}")
endif()
