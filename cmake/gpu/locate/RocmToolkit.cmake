# RocmToolkit.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/locate/RocmToolkit.cmake: where the AMD ROCm toolkit is installed.
#
# One function per vendor, the same on every operating system: ROCM_PATH names the release
# sushicore installed for the machine's AMD cards, and an install of AMD's own packages is found
# where they put it. SR_HIPCC states a compiler in place of both.

# sushiruntime_gpu_locate_rocm_toolkit(<out_root> <out_searched>)
#   Sets <out_root> to the ROCm install root, or to "" when none is found, and
#   <out_searched> to what was looked at.
function(sushiruntime_gpu_locate_rocm_toolkit out_root out_searched)
    set(_searched "ROCM_PATH, hipcc or rocminfo on PATH, /opt/rocm/bin, /opt/rocm-*/bin")
    set(_hipcc "${SR_HIPCC}")
    if(NOT _hipcc AND EXISTS "$ENV{ROCM_PATH}/include/hip/hip_runtime.h")
        file(TO_CMAKE_PATH "$ENV{ROCM_PATH}" _root)
    else()
        sushiruntime_gpu_versioned_prefixes(_prefixes "/opt/rocm-*/bin")
        find_program(_hipcc NAMES hipcc rocminfo PATHS /opt/rocm/bin ${_prefixes} NO_CACHE)
        set(_root "")
        if(_hipcc)
            get_filename_component(_bin "${_hipcc}" DIRECTORY)
            get_filename_component(_root "${_bin}" DIRECTORY)
        endif()
    endif()
    set(${out_root} "${_root}" PARENT_SCOPE)
    set(${out_searched} "${_searched}" PARENT_SCOPE)
endfunction()
