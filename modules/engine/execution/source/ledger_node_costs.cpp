/**************************************************************************/
/* ledger_node_costs.cpp                                                  */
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
 * @file ledger_node_costs.cpp
 * @brief Implements LedgerNodeCosts, node costs measured by a timed run of the plan.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/ledger_node_costs.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        LedgerNodeCosts::LedgerNodeCosts(const std::vector<NodeEventRecord>& records,
                                         const std::vector<std::uint32_t>& registrations,
                                         const NodeCostSource& fallback)
            : measured_(registrations.size(), -1.0), fallback_(fallback)
        {
            std::uint32_t highest = 0;
            for (const std::uint32_t registration : registrations)
                highest = std::max(highest, registration);
            std::vector<std::vector<double>> times(registrations.empty() ? 0 : std::size_t{highest} + 1);
            for (const NodeEventRecord& record : records)
                if (record.node_index < times.size() && record.end_ns > record.start_ns)
                    times[record.node_index].push_back(static_cast<double>(record.end_ns - record.start_ns));

            for (std::size_t position = 0; position < registrations.size(); ++position)
            {
                std::vector<double>& node_times = times[registrations[position]];
                if (node_times.empty())
                    continue;
                const auto middle = node_times.begin() + static_cast<std::ptrdiff_t>(node_times.size() / 2);
                std::nth_element(node_times.begin(), middle, node_times.end());
                measured_[position] = *middle;
            }
        }

        double LedgerNodeCosts::node_ns(std::size_t position) const
        {
            return measured_[position] >= 0.0 ? measured_[position] : fallback_.node_ns(position);
        }

    } // namespace Execution
} // namespace SushiRuntime
