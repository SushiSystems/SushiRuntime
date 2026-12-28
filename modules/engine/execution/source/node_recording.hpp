/**************************************************************************/
/* node_recording.hpp                                                     */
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
 * @file node_recording.hpp
 * @brief Declares record_node(), which records one node of a plan through a queue.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <vector>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Records what @p node submits into @p graph after @p after, and returns the events
         *        a node that depends on it waits for; those are @p after when it submitted nothing.
         * @param recording The private queue @p graph records.
         * @param node A node replay_refusal() accepted; a task body runs once here.
         * @throws What recording throws, and std::runtime_error for an error a body returned.
         * @see modules/engine/execution/source/chain_replay.md
         */
        [[nodiscard]] std::vector<sycl::event> record_node(const ModifiableGraph& graph,
                                                           sycl::queue& recording,
                                                           Internal::Graph::Node& node,
                                                           const std::vector<sycl::event>& after);

    } // namespace Internal::Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
