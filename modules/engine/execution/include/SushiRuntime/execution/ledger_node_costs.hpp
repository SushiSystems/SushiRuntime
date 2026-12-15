/**************************************************************************/
/* ledger_node_costs.hpp                                                  */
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
 * @file ledger_node_costs.hpp
 * @brief Declares LedgerNodeCosts, node costs measured by a timed run of the plan.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/execution/node_cost_source.hpp>
#include <SushiRuntime/report/node_event_record.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Costs each node the median device time a timed run recorded for it, and a node
         *        the run left no time for what @p fallback gives.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class SUSHIRUNTIME_API LedgerNodeCosts final : public NodeCostSource
        {
            public:
                /**
                 * @brief Builds the costs from @p records, which a plan's ProfilingLedger collected.
                 * @param registrations Each node's registration index, by position.
                 * @param fallback Gives the cost of a node with no record; outlives this object.
                 */
                LedgerNodeCosts(const std::vector<NodeEventRecord>& records,
                                const std::vector<std::uint32_t>& registrations,
                                const NodeCostSource& fallback);

                /** @brief Returns the node's median recorded time, or the fallback's cost. */
                [[nodiscard]] double node_ns(std::size_t position) const override;

            private:
                std::vector<double> measured_;   /**< Each node's median time, or a negative value for none. */
                const NodeCostSource& fallback_; /**< The cost of a node with no record. */
        };

    } // namespace Execution
} // namespace SushiRuntime
