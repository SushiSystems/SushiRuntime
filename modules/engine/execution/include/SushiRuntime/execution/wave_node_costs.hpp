/**************************************************************************/
/* wave_node_costs.hpp                                                    */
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
 * @file wave_node_costs.hpp
 * @brief Declares WaveNodeCosts, node costs counted in waves of the device's resident work-items.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/execution/node_cost_source.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Costs each node one node cost per wave of its launched width, a wave being the
         *        work-items the device holds at once; a node of unknown width takes one wave.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class SUSHIRUNTIME_API WaveNodeCosts final : public NodeCostSource
        {
            public:
                /**
                 * @brief Builds the costs of nodes that launch @p widths work-items each.
                 * @param widths Each node's launched width by position, K_WIDTH_UNKNOWN when unknown.
                 * @param node_ns The cost of one wave.
                 * @param wave The work-items the device holds at once, at least one.
                 */
                WaveNodeCosts(const std::vector<std::size_t>& widths, double node_ns, std::uint64_t wave);

                /** @brief Returns the node's waves times the cost of one. */
                [[nodiscard]] double node_ns(std::size_t position) const override;

            private:
                std::vector<double> costs_; /**< The cost of each node, by position. */
        };

    } // namespace Execution
} // namespace SushiRuntime
