# WholeTarget.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/WholeTarget.cmake — the policy of a toolchain that gives the device pass to whole targets.

# sushiruntime_sycl_apply_whole_target(<target> <sources> <compile options> <link options>)
#   Registers <sources> with the toolchain's add_sycl_to_target(), and gives every unit of <target>
#   the compile options and an executable or a shared library the link options.
function(sushiruntime_sycl_apply_whole_target target sources compile link)
    get_target_property(type ${target} TYPE)
    if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY")
        target_link_options(${target} PRIVATE ${link})
    endif()
    if(sources)
        add_sycl_to_target(TARGET ${target} SOURCES ${sources})
    endif()
    target_compile_options(${target} PRIVATE ${compile})
endfunction()
