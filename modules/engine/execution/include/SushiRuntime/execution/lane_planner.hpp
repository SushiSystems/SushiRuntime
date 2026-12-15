/**************************************************************************/
/* lane_planner.hpp                                                       */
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
 * @file lane_planner.hpp
 * @brief Declares LanePlanner, the policy that lays a replayed plan's nodes out on lanes.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <SushiRuntime/execution/lane_plan.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        class ChainDag;

        /**
         * @brief Lays the nodes of a replayed plan out on lanes and chooses the edges recorded
         *        between them; one type per policy.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class LanePlanner
        {
            public:
                /** @brief Destroys the planner. */
                virtual ~LanePlanner() = default;

                /**
                 * @brief Returns the lanes and edges @p dag is recorded with; every dependency of
                 *        @p dag is a kept edge or follows from kept edges.
                 */
                [[nodiscard]] virtual LanePlan plan(const ChainDag& dag) const = 0;

            protected:
                LanePlanner() = default;
                LanePlanner(const LanePlanner&) = default;
                LanePlanner& operator=(const LanePlanner&) = default;
                LanePlanner(LanePlanner&&) = default;
                LanePlanner& operator=(LanePlanner&&) = default;
        };

    } // namespace Execution
} // namespace SushiRuntime
