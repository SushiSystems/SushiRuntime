/**************************************************************************/
/* stated_node_costs.hpp                                                  */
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
 * @file stated_node_costs.hpp
 * @brief Declares StatedNodeCosts, a NodeCostSource that gives the costs it was built with.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include <SushiRuntime/execution/node_cost_source.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /** @brief Gives each node the cost it was built with, so a test fixes a plan's node costs. */
        class StatedNodeCosts final : public NodeCostSource
        {
            public:
                /** @brief Builds the source of @p costs, one per node by position. */
                explicit StatedNodeCosts(std::vector<double> costs) noexcept : costs_(std::move(costs))
                {

                }

                /** @brief Returns the stated cost of the node at @p position. */
                [[nodiscard]] double node_ns(std::size_t position) const override
                {
                    return costs_[position];
                }

            private:
                std::vector<double> costs_; /**< The cost of each node, by position. */
        };

    } // namespace Execution
} // namespace SushiRuntime
