/**************************************************************************/
/* chain_dag.hpp                                                          */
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
 * @file chain_dag.hpp
 * @brief Declares ChainDag, the dependencies of a chained plan's nodes as plain data.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Holds the dependencies of a chained plan's nodes, each node named by its position
         *        in the plan's topological order, so a lane planner reads no engine type.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class SUSHIRUNTIME_API ChainDag final
        {
            public:
                /** @brief One dependency: the node at first runs before the node at second. */
                using Edge = std::pair<std::uint32_t, std::uint32_t>;

                /**
                 * @brief Builds the DAG of @p nodes nodes with @p edges; a repeated edge counts once.
                 * @pre Every edge's first position is below its second, and both are below @p nodes.
                 */
                ChainDag(std::size_t nodes, const std::vector<Edge>& edges);

                /**
                 * @brief Builds the DAG of @p order: an edge from each node to every successor that
                 *        comes later in @p order; a successor outside it is not a node of the step.
                 * @param order A plan's nodes in a topological order, as ChainPlan::order holds them.
                 */
                [[nodiscard]] static ChainDag of(const std::vector<Internal::Graph::Node*>& order);

                /** @brief Returns the number of nodes. */
                [[nodiscard]] std::size_t size() const noexcept
                {
                    return predecessor_offsets_.size() - 1;
                }

                /** @brief Returns the positions of the nodes @p node depends on, in ascending order. */
                [[nodiscard]] span<const std::uint32_t> predecessors(std::size_t node) const noexcept
                {
                    return span<const std::uint32_t>(predecessors_.data() + predecessor_offsets_[node],
                                                     predecessor_offsets_[node + 1] - predecessor_offsets_[node]);
                }

                /** @brief Returns the positions of the nodes that depend on @p node, in ascending order. */
                [[nodiscard]] span<const std::uint32_t> successors(std::size_t node) const noexcept
                {
                    return span<const std::uint32_t>(successors_.data() + successor_offsets_[node],
                                                     successor_offsets_[node + 1] - successor_offsets_[node]);
                }

                /** @brief Returns the number of distinct edges. */
                [[nodiscard]] std::size_t edge_count() const noexcept
                {
                    return predecessors_.size();
                }

                /**
                 * @brief Returns the most nodes that share one depth, a node's depth being the
                 *        longest path of edges that ends at it; zero for no node.
                 */
                [[nodiscard]] std::size_t width() const noexcept
                {
                    return width_;
                }

            private:
                std::vector<std::size_t> predecessor_offsets_; /**< Node v's predecessors are at [offsets[v], offsets[v + 1]). */
                std::vector<std::uint32_t> predecessors_;      /**< Predecessor positions, grouped by node. */
                std::vector<std::size_t> successor_offsets_;   /**< Node v's successors are at [offsets[v], offsets[v + 1]). */
                std::vector<std::uint32_t> successors_;        /**< Successor positions, grouped by node. */
                std::size_t width_ = 0;                        /**< The most nodes at one depth. */
        };

    } // namespace Execution
} // namespace SushiRuntime
