/**************************************************************************/
/* every_edge_planner.hpp                                                 */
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
 * @file every_edge_planner.hpp
 * @brief Declares EveryEdgePlanner, which records every dependency of a plan as an edge.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/README.md
 */

#pragma once

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/execution/lane_planner.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Records every dependency of the plan as an edge and no other, so every node may
         *        run as soon as the nodes it depends on have.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        class SUSHIRUNTIME_API EveryEdgePlanner final : public LanePlanner
        {
            public:
                /**
                 * @brief Returns the plan's order with each dependency as a kept edge; each node is
                 *        its own lane.
                 */
                [[nodiscard]] LanePlan plan(const ChainDag& dag) const override;
        };

    } // namespace Execution
} // namespace SushiRuntime
