/**************************************************************************/
/* node_cost_source.hpp                                                   */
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
 * @file node_cost_source.hpp
 * @brief Declares NodeCostSource, the port a costed lane planner reads each node's cost from.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Gives the device time of each node of a plan, by its position in the plan's order.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class NodeCostSource
        {
            public:
                /** @brief Destroys the source. */
                virtual ~NodeCostSource() = default;

                /** @brief Returns the nanoseconds the node at @p position takes on its lane, at least zero. */
                [[nodiscard]] virtual double node_ns(std::size_t position) const = 0;

            protected:
                NodeCostSource() = default;
                NodeCostSource(const NodeCostSource&) = default;
                NodeCostSource& operator=(const NodeCostSource&) = default;
                NodeCostSource(NodeCostSource&&) = default;
                NodeCostSource& operator=(NodeCostSource&&) = default;
        };

    } // namespace Execution
} // namespace SushiRuntime
