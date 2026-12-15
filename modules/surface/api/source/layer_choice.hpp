/**************************************************************************/
/* layer_choice.hpp                                                       */
/**************************************************************************/
/*                          This file is part of:                         */
/*                              SushiRuntime                              */
/*              https://github.com/SushiSystems/SushiRuntime              */
/*                         https://sushisystems.io                        */
/**************************************************************************/
/* Copyright (c) 2026-present Mustafa Garip & Sushi Systems               */
/*                                                                        */
/* Licensed under the Apache License, Version 2.0 (the "License"); you    */
/* may not use this file except in compliance with the License. You may   */
/* obtain a copy of the License at                                        */
/*                                                                        */
/*     https://www.apache.org/licenses/LICENSE-2.0                        */
/*                                                                        */
/* Unless required by applicable law or agreed to in writing, software    */
/* distributed under the License is distributed on an "AS IS" BASIS,      */
/* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or        */
/* implied. See the License for the specific language governing           */
/* permissions and limitations under the License.                         */
/**************************************************************************/

/**
 * @file layer_choice.hpp
 * @brief Declares choose_run_layer(), which picks the layer a blocking run of a plan takes.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/report/run_report.hpp>

namespace SushiRuntime
{
    /** @brief Declares the engine types this header names only by reference. */
    namespace Internal::Execution
    {
        class RuntimeContext;
    }

    /** @brief Declares the graph types this header names only by reference. */
    namespace Internal::Graph
    {
        struct CompiledGraph;
    }

    namespace Detail
    {
        /**
         * @brief Returns the layer a blocking run of @p steps steps takes: the host when the
         *        graph's policy places it there and the plan can run there, else the scheduler,
         *        layer 1 or layer 2; a replay is recorded the first time the plan takes it.
         * @pre plan.profiling holds what this run asks for.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        [[nodiscard]] ExecutionLayer choose_run_layer(const StepTarget& target,
                                                      Internal::Execution::RuntimeContext& context,
                                                      Internal::Graph::CompiledGraph& plan,
                                                      std::size_t steps);
    } // namespace Detail
} // namespace SushiRuntime
