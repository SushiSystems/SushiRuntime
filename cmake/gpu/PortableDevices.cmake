# PortableDevices.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/PortableDevices.cmake: the GPU backends and the architectures of a build for any machine.

# sushiruntime_gpu_forget_portable_archs()
#   Drops the architectures an earlier configure of this tree took from the toolchain, so that this
#   one asks again. Architectures the caller stated are kept.
macro(sushiruntime_gpu_forget_portable_archs)
    foreach(_sr_fp_vendor IN LISTS SR_GPU_VENDORS)
        set(_sr_fp_variable "${SR_GPU_ARCH_VARIABLE_${_sr_fp_vendor}}")
        if(_sr_fp_variable AND DEFINED ${_sr_fp_variable}_PORTABLE)
            if("${${_sr_fp_variable}}" STREQUAL "${${_sr_fp_variable}_PORTABLE}")
                unset(${_sr_fp_variable})
                unset(${_sr_fp_variable} CACHE)
            endif()
            unset(${_sr_fp_variable}_PORTABLE CACHE)
        endif()
    endforeach()
endmacro()

# sushiruntime_gpu_name_portable_devices(<request>)
#   Replaces auto in <request> with the vendors of the devices that reach every GPU the SYCL
#   toolchain supports, or with cpu when it needs none. Each vendor of <request> whose variable states
#   no architecture gets those of the devices. A vendor whose toolkit is missing stops the
#   configure, unless the toolchain has tools of its own for its GPUs.
macro(sushiruntime_gpu_name_portable_devices _request)
    sushi_sycl_portable_devices(_sr_pd_devices)
    set(_sr_pd_vendors "")
    foreach(_sr_pd_vendor IN LISTS SR_GPU_VENDORS)
        set(_sr_pd_prefix "${SR_GPU_DEVICE_PREFIX_${_sr_pd_vendor}}")
        set(_sr_pd_archs ${_sr_pd_devices})
        list(FILTER _sr_pd_archs INCLUDE REGEX "^${_sr_pd_prefix}")
        if(NOT _sr_pd_archs OR NOT ("${${_request}}" STREQUAL "auto"
                                    OR _sr_pd_vendor IN_LIST ${_request}))
            continue()
        endif()
        list(APPEND _sr_pd_vendors "${_sr_pd_vendor}")
        set(_sr_pd_variable "${SR_GPU_ARCH_VARIABLE_${_sr_pd_vendor}}")
        if(NOT _sr_pd_variable)
            continue()
        endif()
        if(NOT SR_GPU_CAN_COMPILE_${_sr_pd_vendor})
            string(REPLACE ";" "; " _sr_pd_report "${_sr_toolkit_search_report}")
            message(FATAL_ERROR
                "SR_ANY_MACHINE=ON compiles kernels for ${_sr_pd_vendor} too, and its toolkit was "
                "not found. Searched: ${_sr_pd_report}.")
        endif()
        if("${${_sr_pd_variable}}" STREQUAL "")
            list(TRANSFORM _sr_pd_archs REPLACE "^${_sr_pd_prefix}" "")
            set(${_sr_pd_variable} "${_sr_pd_archs}")
            set(${_sr_pd_variable}_PORTABLE "${_sr_pd_archs}" CACHE INTERNAL
                "The value of ${_sr_pd_variable} the toolchain answered")
        endif()
    endforeach()
    if("${${_request}}" STREQUAL "auto")
        set(${_request} "${_sr_pd_vendors}")
        if(NOT _sr_pd_vendors)
            set(${_request} cpu)
        endif()
    endif()
endmacro()
