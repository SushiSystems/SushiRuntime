# SushiRuntimeExamples.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Adds the example programs under applications/examples when SR_BUILD_EXAMPLES is on.

function(sushiruntime_add_examples)
    if(SR_BUILD_EXAMPLES)
        add_subdirectory("${PROJECT_SOURCE_DIR}/applications/examples")
    endif()
endfunction()
