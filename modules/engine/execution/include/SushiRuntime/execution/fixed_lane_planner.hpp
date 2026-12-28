/**************************************************************************/
/* fixed_lane_planner.hpp                                                 */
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
 * @file fixed_lane_planner.hpp
 * @brief Declares FixedLanePlanner, which records a plan on a lane count it is given.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/execution/lane_planner.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        class NodeCostSource;

        /**
         * @brief Schedules the plan onto one lane count by upward rank, whatever step it predicts,
         *        so a measurement can compare lane counts.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class SUSHIRUNTIME_API FixedLanePlanner final : public LanePlanner
        {
            public:
                /**
                 * @brief Builds the planner of at most @p lanes lanes on a device with @p costs,
                 *        whose nodes cost what @p nodes gives.
                 * @param nodes Outlives this object.
                 * @pre @p lanes is at least one.
                 */
                FixedLanePlanner(std::uint32_t lanes, const ReplayCosts& costs,
                                 const NodeCostSource& nodes) noexcept;

                /**
                 * @brief Returns the plan on the lanes given, or on fewer when the plan fills
                 *        fewer.
                 */
                [[nodiscard]] LanePlan plan(const ChainDag& dag) const override;

            private:
                std::uint32_t lanes_;         /**< The most lanes the plan takes. */
                ReplayCosts costs_;           /**< The device's replay costs. */
                const NodeCostSource& nodes_; /**< The cost of each node. */
        };

    } // namespace Internal::Execution
} // namespace SushiRuntime
