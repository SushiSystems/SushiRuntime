/**************************************************************************/
/* offload_state.hpp                                                      */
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
 * @file offload_state.hpp
 * @brief Declares OffloadState, the per-node record of an offload coordinator.
 * @author Mustafa Garip
 * @see modules/engine/task/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

#include <SushiRuntime/handle/global_handle.hpp>

namespace SushiRuntime
{
    class PlacementRules;

    namespace Internal::Graph
    {
        /**
         * @brief Bases the record a coordinator keeps on a node in OffloadState::payload.
         * @see modules/engine/task/README.md
         */
        class OffloadPayload
        {
            public:
                /** @brief Destroys the coordinator's record through OffloadState::payload. */
                virtual ~OffloadPayload() = default;

            protected:
                /** @brief Constructs the base of a coordinator's record. */
                OffloadPayload() = default;
        };

        /**
         * @brief Holds what a node carries for an offload coordinator; absent on most nodes.
         * @see modules/engine/task/README.md
         */
        struct OffloadState
        {
            /**
             * @brief Tells the scheduler to offer this node to the coordinator at dispatch.
             *
             * OffloadCoordinator::prepare() sets it, and clears it for a node it no longer
             * accepts.
             */
            bool offloadable = false;

            /**
             * @brief Counts the dispatches to a worker in this run.
             *
             * The coordinator resets it when the node ends, the scheduler when an aborting run
             * skips the node.
             */
            std::atomic<std::uint32_t> attempts{0};

            /**
             * @brief Lists the handles a double-buffered node reads at its next dispatch.
             *
             * Node::set_live_io() sets it; null on a node with fixed buffers.
             */
            std::shared_ptr<std::vector<GlobalHandle>> live_reads;

            /** @brief Lists the handles a double-buffered node writes; see live_reads. */
            std::shared_ptr<std::vector<GlobalHandle>> live_writes;

            /** @brief Holds the coordinator's own record; OffloadCoordinator::prepare() sets it. */
            std::unique_ptr<OffloadPayload> payload;

            /**
             * @brief Holds the rule set the node's placement_rule points into; null for none.
             *
             * OffloadCoordinator::prepare() sets it from the rules of the node's own compile.
             */
            std::shared_ptr<const PlacementRules> rules;
        };

    } // namespace Graph
} // namespace SushiRuntime
