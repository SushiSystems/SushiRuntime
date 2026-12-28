/**************************************************************************/
/* run_report.hpp                                                         */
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
 * @file run_report.hpp
 * @brief Declares RunReport and the statistics records it carries.
 * @author Mustafa Garip
 * @see modules/foundation/report/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <SushiRuntime/report/layer_steps.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

namespace SushiRuntime
{
    /**
     * @brief Describes the per-NUMA-node execution and work-stealing metrics.
     *
     * Tracks tasks executed locally and stolen across nodes for a single NUMA domain.
     */
    struct NUMANodeStatistics
    {
        int numa_id = -1;                       /**< NUMA node this row describes. Always -1 in v1: one row covers the run. */

        std::size_t cpu_tasks_executed = 0;     /**< Tasks run on CPU devices on this node. */
        std::size_t gpu_tasks_executed = 0;     /**< Tasks run on GPU devices attached to this node. */

        std::size_t tasks_popped_local = 0;     /**< Tasks taken from the worker's own queue. */
        std::size_t tasks_stolen_intra_numa = 0;/**< Steals from a victim on the same NUMA node. */
        std::size_t tasks_stolen_inter_numa = 0;/**< Steals that crossed to another NUMA node. */

        std::size_t local_memory_allocations_bytes = 0; /**< USM bytes pinned to this node. Reserved: always 0 in v1. */
    };

    /**
     * @brief Describes the distributed master-worker offload and network metrics.
     *
     * Tracks tasks shipped to remote workers and bytes transferred across the network.
     */
    struct DistributedStatistics
    {
        std::size_t tasks_offloaded_to_network = 0;  /**< Tasks shipped to remote workers. */
        std::size_t tasks_received_from_network = 0; /**< Remote tasks executed locally. Reserved: always 0 in v1. */

        std::size_t network_bytes_tx = 0;            /**< Total bytes sent. Reserved: always 0 in v1. */
        std::size_t network_bytes_rx = 0;            /**< Total bytes received. Reserved: always 0 in v1. */
    };

    /**
     * @brief Names the execution path that ran a run's steps.
     */
    enum class ExecutionLayer : std::uint8_t
    {
        Scheduler, /**< Nodes dispatched by the worker pool as their predecessors complete. */
        Chain,     /**< Nodes submitted in compiled order to one in-order queue, one wait per run. */
        Replay,    /**< One recorded command graph of the chain's order, submitted once per step. */
        Host       /**< Nodes run on the calling thread through their host forms; no device work. */
    };

    /**
     * @brief Summarizes the execution statistics of a single graph run.
     *
     * Holds the run's outcome, NUMA topology breakdown and distributed network metrics. Timing is
     * not part of it: a RunObserver receives it.
     */
    struct RunReport
    {
        // A. Overall status
        bool is_successful = true;                  /**< Whether the run completed without error. */
        bool cancelled = false;                     /**< Whether the run stopped early on a cancellation request. */
        std::size_t total_tasks_executed = 0;       /**< Local (all NUMA) + remote tasks. */
        /**
         * @brief Path that ran the steps; Chain for a batch that chained some and replayed others.
         */
        ExecutionLayer layer = ExecutionLayer::Scheduler;
        /** @brief The steps by the path that ran them, which add up to the steps of the run. */
        LayerSteps layer_steps;
        bool funnelled = false;                     /**< Whether a submit funnel submitted any of this run's dispatches. */
        /** @brief The recording a replayed run submitted; the defaults for a RunBatch. */
        ReplayStatistics replay;

        // B. Waiting
        double network_latency_wait_ms = 0.0;       /**< Idle time awaiting remote results. Reserved: always 0 in v1. */

        // C. NUMA topology breakdown
        std::vector<NUMANodeStatistics> numa_statistics;      /**< Exactly one entry in v1, with the run's totals; every task counts under device 0's class. */

        // D. Distributed breakdown
        DistributedStatistics distributed_statistics;         /**< Offload and network figures; zero with no cluster. */

        // E. Diagnostics
        std::vector<std::string> warnings;          /**< Non-fatal notes raised during the run. Reserved: always empty in v1. */

        /**
         * @brief Returns the report to its as-constructed state, keeping capacity.
         * @see modules/foundation/report/README.md
         */
        void reset() noexcept
        {
            is_successful = true;
            cancelled = false;
            total_tasks_executed = 0;
            layer = ExecutionLayer::Scheduler;
            layer_steps = LayerSteps{};
            funnelled = false;
            replay = ReplayStatistics{};

            network_latency_wait_ms = 0.0;

            numa_statistics.clear();
            distributed_statistics = DistributedStatistics{};

            warnings.clear();
        }
    };

} // namespace SushiRuntime
