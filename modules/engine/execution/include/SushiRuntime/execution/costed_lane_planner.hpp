/**************************************************************************/
/* costed_lane_planner.hpp                                                */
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
 * @file costed_lane_planner.hpp
 * @brief Declares CostedLanePlanner, which records a plan on the lane count it predicts fastest.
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
         * @brief Schedules the plan onto 1, 2, 4 and more lanes up to its width by upward rank,
         *        and records the lane count whose predicted step is shortest; a tie goes to fewer.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class SUSHIRUNTIME_API CostedLanePlanner final : public LanePlanner
        {
            public:
                /** @brief The most lanes the planner schedules a plan onto, however wide it is. */
                static constexpr std::uint32_t K_MOST_LANES = 128;

                /**
                 * @brief Builds the planner of a device with @p costs, whose nodes cost what @p nodes gives.
                 * @param nodes Outlives this object.
                 */
                CostedLanePlanner(const ReplayCosts& costs, const NodeCostSource& nodes) noexcept;

                /** @brief Returns the plan of the lane count with the shortest predicted step. */
                [[nodiscard]] LanePlan plan(const ChainDag& dag) const override;

            private:
                ReplayCosts costs_;           /**< The device's replay costs. */
                const NodeCostSource& nodes_; /**< The cost of each node. */
        };

    } // namespace Execution
} // namespace SushiRuntime
