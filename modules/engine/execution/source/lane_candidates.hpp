/**************************************************************************/
/* lane_candidates.hpp                                                    */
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
 * @file lane_candidates.hpp
 * @brief Declares lane_candidates(), the lane plans a chained plan may be recorded with.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#pragma once

#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/execution/lane_plan.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct CompiledGraph;
    }

    namespace Internal::Execution
    {
        class RuntimeContext;

        /**
         * @brief Returns the distinct lane plans the runtime's replay settings record @p graph's
         *        chain with on @p queue's device, the one to record first at the front.
         *
         * Costed gives the cost model's lanes, every edge and one lane, the shortest predicted step
         * first; without a race, or with a fixed lane count, it gives one plan.
         * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
         */
        [[nodiscard]] std::vector<LanePlan>
        lane_candidates(RuntimeContext& context, const Internal::Graph::CompiledGraph& graph,
                        sycl::queue& queue);

    } // namespace Execution
} // namespace SushiRuntime
