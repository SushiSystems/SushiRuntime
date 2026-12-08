/**************************************************************************/
/* planned_homes.cpp                                                      */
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
 * @file planned_homes.cpp
 * @brief Implements planned_home_nodes() and planned_homes().
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/planned_homes.hpp>

#include <initializer_list>
#include <optional>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns whether node of problem is fixed to an executor reached through a link. */
            [[nodiscard]] bool is_fixed_beyond_a_link(const PartitionProblem& problem, std::size_t node)
            {
                const std::optional<PlannedExecutor>& placed = problem.nodes[node].placed;
                if (!placed)
                    return false;
                for (const PartitionDevice& device : problem.devices)
                {
                    if (device.executor == *placed)
                        return device.link != nullptr;
                }
                return false;
            }
        } // namespace

        std::map<GlobalHandle, std::size_t> planned_home_nodes(const PartitionProblem& problem)
        {
            std::map<GlobalHandle, std::size_t> homes;
            for (const bool writers : {true, false})
            {
                for (std::size_t node = 0; node < problem.nodes.size(); ++node)
                {
                    const PartitionNode& entry = problem.nodes[node];
                    if (is_fixed_beyond_a_link(problem, node))
                        continue;
                    for (const std::size_t buffer : writers ? entry.writes : entry.reads)
                    {
                        if (!problem.buffers[buffer].device)
                            homes.emplace(problem.buffers[buffer].handle, node);
                    }
                }
            }
            return homes;
        }

        std::map<GlobalHandle, PlannedExecutor> planned_homes(const PartitionModel& model,
                                                              const std::vector<std::size_t>& placement)
        {
            std::map<GlobalHandle, PlannedExecutor> homes;
            for (const auto& home : planned_home_nodes(model.problem()))
                homes.emplace(home.first, model.executor(placement[home.second]));
            return homes;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
