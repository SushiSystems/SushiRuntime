/**************************************************************************/
/* runtime_settings.hpp                                                   */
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
 * @file runtime_settings.hpp
 * @brief Declares RuntimeSettings, its worker pool mapping and the pool type names.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <SushiRuntime/machine/pin_policy.hpp>
#include <SushiRuntime/machine/replay_lanes.hpp>
#include <SushiRuntime/machine/worker_pool.hpp>
#include <SushiRuntime/scheduler/worker_pool_settings.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Holds the runtime-wide settings chosen once, when the runtime is created.
         * @see modules/engine/execution/README.md
         */
        struct RuntimeSettings
        {
            /**
             * @brief Sets how many worker threads run; 0 means one per logical core.
             * @see modules/engine/execution/README.md
             */
            std::size_t worker_count = 0;

            /**
             * @brief Sets the first core of the range workers are pinned into.
             * @see modules/engine/execution/README.md
             */
            std::size_t first_core = 0;

            /** @brief Whether workers are bound to cores at all. */
            PinPolicy pinning = PinPolicy::Pin;

            /**
             * @brief Turns on the background thermal rebalancer; off by default.
             * @see modules/engine/execution/README.md
             */
            bool rebalancer = false;

            /**
             * @brief Runs every graph on the work-stealing scheduler, never on the in-order chain.
             *
             * Off by default: a chainable plan then submits from the calling
             * thread to one in-order queue. On, every run takes the scheduler
             * path, for comparison and debugging. RunReport::layer names the
             * path a run took either way.
             */
            bool force_scheduler = false;

            /**
             * @brief Runs every chained plan on layer 1, never replayed, even when its graph opted in.
             *
             * Off by default. On, a plan that would replay a recorded step submits its nodes
             * one by one instead, for comparison and debugging.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            bool force_chain = false;

            /**
             * @brief Submits the scheduler's kernel nodes from one thread per device; off by default.
             * @see docs/design/GRAPH_REPLAY/SUBMIT_FUNNEL.md
             */
            bool submit_funnel = false;

            /**
             * @brief Lays a replayed plan's nodes out as the fastest of a cost model's lanes, every
             *        edge and one lane, raced on the plan's first steps; as one lane; or with every
             *        dependency as an edge; Costed by default.
             * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
             */
            ReplayLanes replay_lanes = ReplayLanes::Costed;

            /**
             * @brief Lays a replayed plan's nodes out on this many lanes and races nothing, under
             *        ReplayLanes::Costed; 0 lets the cost model and the race choose.
             * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
             */
            std::uint32_t replay_lane_count = 0;

            /**
             * @brief Races the candidate layouts on a replayed plan's own steps; off, the layout
             *        the cost model predicts fastest is kept.
             * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
             */
            bool replay_race = true;

            /**
             * @brief Caps the nodes a launch of several steps records, so a replayed plan of half
             *        as many or fewer runs several steps a launch.
             * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
             */
            std::size_t replay_launch_nodes = 16;

            /**
             * @brief Replays on every device that reports the oneAPI graph extension, also one of a
             *        backend layer 2 was not verified on; off by default.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            bool replay_unverified_backends = false;

            /**
             * @brief Maps Device USM on guarded host pages that fault outside the runtime's kernels
             *        and copies; off by default.
             *
             * Every device must be a CPU device; create() refuses any other.
             * @see modules/engine/execution/README.md
             */
            bool guard_device_memory = false;

            /**
             * @brief Names the device profile file read once at create; empty for none.
             *
             * A file that is there prices every planned copy through CostModel. With no file at the
             * path, create measures every device and writes it. Empty prices copies by their bytes.
             * @see modules/engine/coherence/README.md
             */
            std::string device_profile_file;
        };

        /** @brief Returns the worker pool a RuntimeSettings asks the scheduler for. */
        [[nodiscard]] inline Internal::Scheduler::WorkerPoolSettings
        worker_pool_settings(const RuntimeSettings& settings) noexcept
        {
            Internal::Scheduler::WorkerPoolSettings pool;
            pool.worker_count = settings.worker_count;
            pool.first_core = settings.first_core;
            pool.pinning = settings.pinning;
            pool.submit_funnel = settings.submit_funnel;
            return pool;
        }

    } // namespace Execution
} // namespace SushiRuntime
