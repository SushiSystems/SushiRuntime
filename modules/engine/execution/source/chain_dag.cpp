/**************************************************************************/
/* chain_dag.cpp                                                          */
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
 * @file chain_dag.cpp
 * @brief Implements ChainDag, the dependencies of a chained plan's nodes as plain data.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/chain_dag.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Marks a plan index whose node is not in the order. */
            constexpr std::uint32_t K_NOT_IN_ORDER = std::numeric_limits<std::uint32_t>::max();

            /**
             * @brief Groups @p edges by the end @p key reads, into @p offsets and @p ends.
             * @param key Returns the node an edge is grouped under.
             * @param value Returns the node stored for an edge.
             */
            template <class Key, class Value>
            void group_edges(std::size_t nodes, const std::vector<ChainDag::Edge>& edges, Key key,
                             Value value, std::vector<std::size_t>& offsets,
                             std::vector<std::uint32_t>& ends)
            {
                offsets.assign(nodes + 1, 0);
                for (const ChainDag::Edge& edge : edges)
                    ++offsets[key(edge) + 1];
                for (std::size_t node = 0; node < nodes; ++node)
                    offsets[node + 1] += offsets[node];
                ends.resize(edges.size());
                std::vector<std::size_t> cursor(offsets.begin(), offsets.end() - 1);
                for (const ChainDag::Edge& edge : edges)
                    ends[cursor[key(edge)]++] = value(edge);
            }
        } // namespace

        ChainDag::ChainDag(std::size_t nodes, const std::vector<Edge>& edges)
        {
            std::vector<Edge> distinct(edges);
            std::sort(distinct.begin(), distinct.end());
            distinct.erase(std::unique(distinct.begin(), distinct.end()), distinct.end());
            for (const Edge& edge : distinct)
                SR_ASSERT(edge.first < edge.second && edge.second < nodes,
                          "A ChainDag edge runs forward between two of its nodes.");

            group_edges(nodes, distinct, [](const Edge& edge) { return edge.second; },
                        [](const Edge& edge) { return edge.first; }, predecessor_offsets_, predecessors_);
            group_edges(nodes, distinct, [](const Edge& edge) { return edge.first; },
                        [](const Edge& edge) { return edge.second; }, successor_offsets_, successors_);

            // Positions are topological, so every predecessor's depth is known before its node's.
            std::vector<std::size_t> depth(nodes, 0);
            std::vector<std::size_t> at_depth(nodes, 0);
            for (std::size_t node = 0; node < nodes; ++node)
            {
                for (const std::uint32_t before : predecessors(node))
                    depth[node] = std::max(depth[node], depth[before] + 1);
                width_ = std::max(width_, ++at_depth[depth[node]]);
            }
        }

        ChainDag ChainDag::of(const std::vector<Internal::Graph::Node*>& order)
        {
            std::size_t plan_size = 0;
            for (const Internal::Graph::Node* node : order)
                plan_size = std::max(plan_size, node->plan_index + 1);
            std::vector<std::uint32_t> position_of(plan_size, K_NOT_IN_ORDER);
            for (std::size_t position = 0; position < order.size(); ++position)
                position_of[order[position]->plan_index] = static_cast<std::uint32_t>(position);

            std::vector<Edge> edges;
            for (std::size_t position = 0; position < order.size(); ++position)
                order[position]->for_each_successor([&](const Internal::Graph::Node* successor)
                {
                    const std::size_t index = successor->plan_index;
                    if (index >= plan_size || position_of[index] == K_NOT_IN_ORDER)
                        return;
                    // An edge back to an earlier node orders two steps, which the submissions order.
                    if (position_of[index] > position)
                        edges.emplace_back(static_cast<std::uint32_t>(position), position_of[index]);
                });
            return ChainDag(order.size(), edges);
        }

    } // namespace Execution
} // namespace SushiRuntime
