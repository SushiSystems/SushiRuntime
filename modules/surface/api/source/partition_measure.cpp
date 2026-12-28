/**************************************************************************/
/* partition_measure.cpp                                                  */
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
 * @file partition_measure.cpp
 * @brief Implements measure_partitioned_run() and fold_partition_ledger(), which also rebalances.
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include "partition_measure.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/device_profile/dispatch_observation.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/partition_session/part_delivery.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/report/node_table.hpp>

#include "graph_partition.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        bool is_measured(const GraphPartition* partition) noexcept
        {
            return partition != nullptr && partition->session() != nullptr &&
                   partition->session()->has_plan();
        }

        void measure_partitioned_run(Internal::Coherence::ProfileStore& profiles, const GraphPartition* partition,
                                     const Internal::Graph::CompiledGraph& plan, std::size_t steps, double seconds)
        {
            if (!is_measured(partition))
                return;
            Internal::Coherence::PartitionSession* session = partition->session();
            std::vector<Internal::Coherence::DispatchObservation> dispatches;
            const std::shared_ptr<const NodeTable>& table =
                plan.observation.table ? plan.observation.table : plan.node_table;
            if (plan.profiling && table != nullptr)
            {
                Internal::Coherence::DeviceKeyTable devices;
                for (const Internal::Coherence::PartitionDevice& device : session->devices())
                    devices.by_index.push_back(device_of(device.executor));
                dispatches = Internal::Coherence::observe_dispatches(plan.observation.events, *table, devices);
            }
            // The parts' times reach the store's size buckets and the session's rebalance through the same list.
            if (plan.profiling && !plan.part_records.empty())
            {
                Internal::Coherence::DeviceKeyTable devices;
                for (const Internal::Coherence::PartitionDevice& device : session->devices())
                    devices.by_index.push_back(device_of(device.executor));
                const std::vector<Internal::Coherence::DispatchObservation> parts = Internal::Coherence::deliver_part_records(
                    plan.part_records, plan.observation.device_clocks, devices, profiles);
                dispatches.insert(dispatches.end(), parts.begin(), parts.end());
            }
            static_cast<void>(session->measure(partition->placed_problem_hash(), steps, seconds, dispatches));
        }

        void fold_partition_ledger(Internal::Coherence::ProfileStore& profiles, const std::string& path,
                                   const GraphPartition* partition)
        {
            if (!is_measured(partition))
                return;
            Internal::Coherence::PartitionSession* session = partition->session();
            // A replaying runtime may have no profile file; its horizons still put the journal's next plan in force.
            if (!path.empty())
            {
                const Result<bool> folded =
                    session->fold_into(profiles, std::filesystem::path(path));
                if (!folded)
                    SR_LOG_WARN(K_API_LOG_CATEGORY,
                                "The measured device times were not folded into the profile file {}: {}; the next "
                                "run reads the file as it was.",
                                path, folded.error().message);
            }
            // A changed plan raises the session's generation, and the next commit places the graph again.
            static_cast<void>(session->rebalance());
        }
    } // namespace Detail
} // namespace SushiRuntime
