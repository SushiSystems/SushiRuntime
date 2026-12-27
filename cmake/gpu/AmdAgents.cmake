# AmdAgents.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/AmdAgents.cmake: which AMD GPUs this machine holds, as the tools of a ROCm toolkit say.

include_guard(GLOBAL)

# The tools that are asked, in order, until one names a GPU. Each has a function
# sushiruntime_gpu_parse_<tool>(<out_cards> <out_integrated> <report>) below. hipInfo is the one
# on Windows; rocm_agent_enumerator answers a user who may not open the GPU, and tells no card
# from a GPU inside a processor.
set(SR_AMD_PROBES hipInfo rocminfo rocm_agent_enumerator)

# sushiruntime_gpu_sort_amd_agents(<out_cards> <out_integrated> <report> <heading> <isa> <inside>)
#   Splits <report> at each match of <heading>, reads the ISA of a part with <isa>, and sets
#   <out_integrated> to the ISAs of the parts that match <inside> and <out_cards> to the others,
#   both without repeats. An empty <inside> matches none.
function(sushiruntime_gpu_sort_amd_agents out_cards out_integrated report heading isa inside)
    set(cards "")
    set(integrated "")
    string(REGEX REPLACE "[][;]" " " report "${report}")
    string(REGEX REPLACE "${heading}" ";" agents "${report}")
    foreach(agent IN LISTS agents)
        # A processor is gfx000 to rocm_agent_enumerator.
        if(NOT agent MATCHES "${isa}" OR CMAKE_MATCH_1 STREQUAL "gfx000")
            continue()
        endif()
        set(name "${CMAKE_MATCH_1}")
        if(inside AND agent MATCHES "${inside}")
            list(APPEND integrated "${name}")
        else()
            list(APPEND cards "${name}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES cards)
    list(REMOVE_DUPLICATES integrated)
    set(${out_cards} "${cards}" PARENT_SCOPE)
    set(${out_integrated} "${integrated}" PARENT_SCOPE)
endfunction()

macro(sushiruntime_gpu_parse_hipInfo out_cards out_integrated report)
    sushiruntime_gpu_sort_amd_agents(${out_cards} ${out_integrated} "${report}"
        "device#[ \t]" "gcnArchName:[ \t]*(gfx[0-9a-f]+)" "isIntegrated:[ \t]*1")
endmacro()

macro(sushiruntime_gpu_parse_rocminfo out_cards out_integrated report)
    sushiruntime_gpu_sort_amd_agents(${out_cards} ${out_integrated} "${report}"
        "\nAgent[ \t]" "\n[ \t]+Name:[ \t]+(gfx[0-9a-f]+)" "Memory Properties:[ \t]*APU")
endmacro()

macro(sushiruntime_gpu_parse_rocm_agent_enumerator out_cards out_integrated report)
    sushiruntime_gpu_sort_amd_agents(${out_cards} ${out_integrated} "${report}"
        "\n" "^[ \t]*(gfx[0-9a-f]+)" "")
endmacro()

# sushiruntime_gpu_read_amd_agents(<out_cards> <out_integrated> <toolkit_root>)
#   Sets <out_cards> to the ISA of each AMD card and <out_integrated> to that of each GPU inside a
#   processor, as the first tool of the toolkit that names a GPU reports them.
function(sushiruntime_gpu_read_amd_agents out_cards out_integrated toolkit_root)
    set(cards "")
    set(integrated "")
    foreach(probe IN LISTS SR_AMD_PROBES)
        find_program(program ${probe} HINTS "${toolkit_root}/bin" NO_CACHE)
        if(program)
            execute_process(COMMAND "${program}" OUTPUT_VARIABLE report ERROR_QUIET)
            cmake_language(CALL sushiruntime_gpu_parse_${probe} cards integrated "${report}")
        endif()
        unset(program)
        if(cards OR integrated)
            break()
        endif()
    endforeach()
    set(${out_cards} "${cards}" PARENT_SCOPE)
    set(${out_integrated} "${integrated}" PARENT_SCOPE)
endfunction()
