/**************************************************************************/
/* kokkos_graph_backend.cuh                                               */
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
 * @file kokkos_graph_backend.cuh
 * @brief Declares KokkosGraphBackend, which builds a step as a Kokkos::Experimental::Graph.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <Kokkos_Core.hpp>
#include <Kokkos_Graph.hpp>

namespace GraphRuntimes
{
    /**
     * @brief Builds a step with then_parallel_for and when_all inside create_graph,
     *        instantiates it once and submits it per step.
     *
     * when_all takes a fixed count of nodes, so a join of more than K_JOIN_WIDTH nodes is a
     * tree of when_all nodes, each over at most K_JOIN_WIDTH.
     */
    class KokkosGraphBackend
    {
        public:
            /** @brief Names the path in the CSV. */
            static constexpr const char* K_PATH = "graph";

            /** @brief Names a node of the graph, its kernel type erased. */
            using Node = Kokkos::Experimental::GraphNodeRef<Kokkos::Cuda>;

            /** @brief The most nodes one when_all joins. */
            static constexpr std::size_t K_JOIN_WIDTH = 16;

            /** @brief Builds @p program's step into a new graph and instantiates it. */
            template <class Program>
            [[nodiscard]] bool prepare(const Program& program)
            {
                graph_.reset();
                graph_ = Kokkos::Experimental::create_graph<Kokkos::Cuda>(
                    [&](const auto& root)
                    {
                        root_ = root;
                        program.build(*this);
                    });
                root_ = Node();
                graph_->instantiate();
                return true;
            }

            /** @brief Submits the graph once on the instance. */
            template <class Program>
            [[nodiscard]] bool run_step(const Program&)
            {
                graph_->submit(instance_);
                return true;
            }

            /** @brief Fences the instance. */
            [[nodiscard]] bool wait()
            {
                instance_.fence();
                return true;
            }

            /** @brief Adds a parallel_for node of @p count items after the @p after_count nodes. */
            template <class Body>
            Node add(std::size_t count, const Body& body, const Node* after,
                     std::size_t after_count)
            {
                return predecessor(after, after_count).then_parallel_for(count, body);
            }

            /** @brief Returns an empty string: Kokkos aborts on a failure. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return failure_;
            }

        private:
            /** @brief Returns the node a new node follows: the root, the one node or a join. */
            Node predecessor(const Node* after, std::size_t count) const
            {
                if (count == 0)
                    return root_;
                if (count == 1)
                    return after[0];
                return join(after, count);
            }

            /** @brief Returns one node that follows the @p count nodes, as a tree of when_all. */
            static Node join(const Node* nodes, std::size_t count)
            {
                static constexpr std::array<Node (*)(const Node*), K_JOIN_WIDTH - 1> joins =
                    when_all_table(std::make_index_sequence<K_JOIN_WIDTH - 1>{});
                std::vector<Node> level;
                for (std::size_t first = 0; first < count; first += K_JOIN_WIDTH)
                {
                    const std::size_t width = std::min(K_JOIN_WIDTH, count - first);
                    level.push_back(width == 1 ? nodes[first] : joins[width - 2](nodes + first));
                }
                return level.size() == 1 ? level.front() : join(level.data(), level.size());
            }

            /** @brief Returns when_all over the nodes at the indices I. */
            template <std::size_t... I>
            static Node when_all_of(const Node* nodes, std::index_sequence<I...>)
            {
                return Kokkos::Experimental::when_all(nodes[I]...);
            }

            /** @brief Returns when_all over the first N nodes. */
            template <std::size_t N>
            static Node when_all_n(const Node* nodes)
            {
                return when_all_of(nodes, std::make_index_sequence<N>{});
            }

            /** @brief Returns the when_all of each width from two to K_JOIN_WIDTH, at width - 2. */
            template <std::size_t... W>
            static constexpr std::array<Node (*)(const Node*), sizeof...(W)> when_all_table(
                std::index_sequence<W...>)
            {
                return {&when_all_n<W + 2>...};
            }

            Kokkos::Cuda instance_; /**< The Cuda instance. */
            std::optional<Kokkos::Experimental::Graph<Kokkos::Cuda>> graph_; /**< The graph. */
            Node root_;             /**< The root while a graph is built. */
            std::string failure_;   /**< Always empty. */
    };
} // namespace GraphRuntimes
