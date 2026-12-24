# Toolchains.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/Toolchains.cmake — the SYCL toolchains SR_SYCL_TOOLCHAIN can name.
#
# A toolchain is one line below and two files. sycl/<File>.cmake answers what this tree asks and
# sycl/package/<File>.cmake what this tree and a consumer both need. Nothing else names one.
#
# sycl/<File>.cmake sets
#   SR_SYCL_TAKES_DRIVER_OPTIONS     whether its device compiler takes the options of DPC++'s driver
#   SR_SYCL_RUNTIME_PATTERNS         the file names of the libraries a program needs on Windows
#   SR_SYCL_OPTIONAL_LIBRARIES       the names of those a program opens only when they are there
#   SR_SYCL_QUARANTINED_TESTS        the tests that fail on it alone, each with its issue
# and defines
#   sushiruntime_sycl_toolchain_find_compiler(<out>)      the compiler when the caller names none
#   sushiruntime_sycl_toolchain_prepare_project()         what CMake's compiler probe needs
#   sushiruntime_sycl_toolchain_configure()               sets SR_SYCL_PER_SOURCE, whether one unit
#                                                         of a target can take the device pass
#   sushiruntime_sycl_toolchain_publish_devices()         the declared GPUs in its own spelling, and
#                                                         in SR_SYCL_DEVICES for the package
#   sushiruntime_sycl_toolchain_apply(<target> <sources> <device sources> <host headers>)
#                                                         the pass and the link of one target
#   sushiruntime_sycl_toolchain_runtime_folder(<out>)     where the libraries of the patterns lie

# sushiruntime_sycl_declare_toolchain(<name> <File> <regex>)
#   Adds a toolchain. The regex matches the compilers it works with. A compiler nobody stated a
#   toolchain for belongs to the first one that matches.
macro(sushiruntime_sycl_declare_toolchain name file compilers)
    list(APPEND SR_SYCL_TOOLCHAINS "${name}")
    set(SR_SYCL_FILE_${name} "${file}")
    set(SR_SYCL_COMPILERS_${name} "${compilers}")
endmacro()

set(SR_SYCL_TOOLCHAINS "")
sushiruntime_sycl_declare_toolchain(adaptivecpp AdaptiveCpp "acpp|syclcc")
sushiruntime_sycl_declare_toolchain(oneapi OneApi "icpx|icx-cl|icx")
sushiruntime_sycl_declare_toolchain(intel-llvm IntelLlvm "clang[+][+]")
# After intel-llvm: a clang++ alone is DPC++'s, and SushiSYCL is always stated.
sushiruntime_sycl_declare_toolchain(sushisycl SushiSycl "clang[+][+]")

# sushiruntime_sycl_toolchain_of(<out> <compiler>)
#   Sets <out> to the toolchain <compiler> belongs to, or to nothing.
function(sushiruntime_sycl_toolchain_of out compiler)
    foreach(name IN LISTS SR_SYCL_TOOLCHAINS)
        if(compiler MATCHES "${SR_SYCL_COMPILERS_${name}}")
            set(${out} "${name}" PARENT_SCOPE)
            return()
        endif()
    endforeach()
    set(${out} "" PARENT_SCOPE)
endfunction()
