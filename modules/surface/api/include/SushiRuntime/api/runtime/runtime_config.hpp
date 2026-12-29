/**************************************************************************/
/* runtime_config.hpp                                                     */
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
 * @file runtime_config.hpp
 * @brief Declares RuntimeConfig, the one struct Runtime::create() takes, and its type names.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <SushiRuntime/machine/node_label.hpp>
#include <SushiRuntime/machine/pin_policy.hpp>
#include <SushiRuntime/machine/replay_lanes.hpp>
#include <SushiRuntime/machine/worker_pool.hpp>
#include <SushiRuntime/machine/device_filter.hpp>

namespace SushiRuntime
{
    /**
     * @brief Holds every setting chosen once, when Runtime::create() builds a runtime.
     * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
     */
    struct RuntimeConfig
    {
        DeviceFilter devices;               /**< Which devices the runtime drives. */
        std::size_t worker_count = 0;       /**< Worker threads; 0 is one per logical core. */
        std::size_t first_core = 0;         /**< First core of the range workers pin into. */
        PinPolicy pinning = PinPolicy::Pin; /**< Whether workers bind to cores at all. */
        bool rebalancer = false;            /**< Starts the background thermal rebalancer. */
        bool force_scheduler = false;       /**< Runs every graph on the work-stealing path. */
        bool force_chain = false;           /**< Runs a chained plan on layer 1 even when its graph allows a replay. */
        bool submit_funnel = false;         /**< Submits the scheduler's device work from one thread per device. */
        ReplayLanes replay_lanes = ReplayLanes::Costed; /**< How a replayed plan's nodes are laid out as concurrent lanes. */

        /**
         * @brief Lanes a replayed plan is laid out on under ReplayLanes::Costed, with no race; 0
         *        lets the cost model and the race choose.
         */
        std::uint32_t replay_lane_count = 0;

        /**
         * @brief Races the candidate layouts on a plan's own steps; off keeps the predicted one.
         */
        bool replay_race = true;
        /** @brief Nodes a launch of several steps of a replayed plan records at most. */
        std::size_t replay_launch_nodes = 16;
        /** @brief Replays on a device whose backend no test of the runtime covers. */
        bool replay_unverified_backends = false;

        /**
         * @brief Makes a host access to Device memory outside the runtime's kernels and copies fault.
         *        Every device must be a CPU device, or create() refuses with Unsupported.
         */
        bool guard_device_memory = false;

        /** @brief The machine's name in NodeFacts; empty is the host name. */
        std::string node_name;

        /** @brief Labels the machine reports in NodeFacts, in order. */
        std::vector<NodeLabel> labels;

        /**
         * @brief The device profile file read once at create; empty prices copies by their bytes.
         *        A path with no file is measured and written at create. A file that cannot be read refuses create().
         */
        std::string device_profile_file;
    };
} // namespace SushiRuntime
