/**************************************************************************/
/* offload_policy.hpp                                                     */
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
 * @file offload_policy.hpp
 * @brief Declares OffloadPolicy, WorkerLoad and the least-loaded offload policy.
 * @author Mustafa Garip
 * @see modules/extension/cluster_load/README.md
 */

#pragma once

#include <cstdint>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/machine/node_facts.hpp>

namespace SushiRuntime
{

    namespace Distributed
    {
        /**
         * @brief Holds what a policy may know about one worker when it picks.
         */
        struct WorkerLoad
        {
            int           worker_id  = -1;    /**< The worker's id: the value of its PeerID. */
            bool          alive      = false; /**< Registered and heard from within liveness. */
            std::uint32_t inflight   = 0;     /**< Tasks dispatched to it and not settled. */
            std::uint64_t free_mem   = 0;     /**< Free device memory in bytes, from its PONG. */
            std::uint32_t rtt_micros = 0;     /**< Round trip of its last PING in microseconds. */
            double bytes_per_second = 0.0;    /**< Bandwidth over the transfers its link carried, weighted as device times are; 0 before one. */

            /**
             * @brief The name, operating system, labels and devices the worker registered with.
             *
             * Not null in a load the directory builds. It is valid for the duration of the
             * pick_worker() call only; a policy that keeps a fact copies it.
             */
            const NodeFacts* facts = nullptr;
        };

        /**
         * @brief Chooses the worker that runs an offloadable task, or none.
         *
         * pick_worker() runs on a pool worker at dispatch, under the worker directory's lock,
         * so two calls never overlap. It returns quickly and calls nothing of the Cluster,
         * the coordinator or the transport; a call back deadlocks.
         */
        class SUSHIRUNTIME_API OffloadPolicy
        {
            public:
                /** @brief Destroys the policy through the pointer the cluster owns. */
                virtual ~OffloadPolicy() = default;

                /**
                 * @brief Picks a worker for a task.
                 * @param task The task's name, operation and parameters; valid during the call.
                 * @param workers The registered workers that have room; valid during the call.
                 * @param est_bytes Bytes of the task's inputs, an upper bound on what crosses.
                 * @return The worker_id of one entry of @p workers, or nothing to run locally.
                 */
                virtual std::optional<int> pick_worker(
                    const NodeOptions& task, SushiRuntime::span<const WorkerLoad> workers,
                    std::uint64_t est_bytes) = 0;
        };

        /**
         * @brief Picks the worker with the lowest estimated time to finish the task.
         *
         * The estimate adds the round trip, the transfer time and the worker's backlog; a
         * task below the byte threshold stays local.
         */
        class SUSHIRUNTIME_API LeastLoadedOffloadPolicy final : public OffloadPolicy
        {
            public:
                /**
                 * @brief Builds the policy.
                 * @param min_offload_bytes Tasks whose inputs are smaller run locally.
                 */
                explicit LeastLoadedOffloadPolicy(std::uint64_t min_offload_bytes = 64 * 1024)
                    : min_offload_bytes_(min_offload_bytes)
                {

                }

                /** @brief Picks the live worker with the lowest estimate, or none. */
                std::optional<int> pick_worker(const NodeOptions& task,
                                               SushiRuntime::span<const WorkerLoad> workers,
                                               std::uint64_t est_bytes) override;

            private:
                /** @brief Holds the input size below which a task stays local. */
                std::uint64_t min_offload_bytes_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
