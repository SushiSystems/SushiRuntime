/**************************************************************************/
/* node_recording.cpp                                                     */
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
 * @file node_recording.cpp
 * @brief Implements record_node(), which records one node of a plan through a queue.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include "node_recording.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <type_traits>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/small_event_vector.hpp>
#include <SushiRuntime/task/task_submission.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Says that @p Graph does not list its nodes. */
            template <class Graph, class = void>
            struct ListsNodes : std::false_type
            {
            };

            /** @brief Says that @p Graph lists its nodes, as the extension defines. */
            template <class Graph>
            struct ListsNodes<Graph,
                              std::void_t<decltype(std::declval<const Graph&>().get_nodes())>>
                : std::true_type
            {
            };

            /**
             * @brief Returns how many nodes @p graph has, or nothing from one that does not list
             *        them.
             */
            template <class Graph>
            std::optional<std::size_t> node_count(const Graph& graph)
            {
                if constexpr (ListsNodes<Graph>::value)
                    return graph.get_nodes().size();
                else
                    return std::nullopt;
            }
        } // namespace

        std::vector<sycl::event> record_node(const ModifiableGraph& graph, sycl::queue& recording,
                                             Internal::Graph::Node& node,
                                             const std::vector<sycl::event>& after)
        {
            const bool is_body =
                node.execution_mode() == Internal::Scheduler::Task::ExecutionMode::Host;
            const std::optional<std::size_t> count_before =
                is_body ? node_count(graph) : std::nullopt;
            Internal::Graph::SmallEventVector dependencies;
            dependencies = after;
            const Result<sycl::event> submitted =
                Internal::Graph::submit_task(recording, node, &dependencies, nullptr);
            if (!submitted)
                throw std::runtime_error(submitted.error().message);
            if (!is_body)
                return {submitted.value()};
            // The event of a body that submitted nothing names no node, which such a graph refuses.
            if (count_before && node_count(graph) == count_before)
                return after;
            std::vector<sycl::event> ends = count_before ? std::vector<sycl::event>{} : after;
            ends.push_back(submitted.value());
            return ends;
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
