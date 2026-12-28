/**************************************************************************/
/* replay_executable.hpp                                                  */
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
 * @file replay_executable.hpp
 * @brief Declares ReplayExecutable, a finalized recording and the words its nodes read.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/profile/profile.hpp>

#include "window_words.hpp"

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Holds a plan's finalized command graph and the words its late-bound nodes read,
         *        and submits it with no event.
         * @see modules/engine/execution/source/chain_replay.md
         */
        class ReplayExecutable final
        {
            public:
                /**
                 * @brief Allocates words on @p queue's device for each late-bound node of @p order.
                 * @throws std::bad_alloc when the words cannot be allocated.
                 */
                ReplayExecutable(const sycl::queue& queue,
                                 const std::vector<Internal::Graph::Node*>& order);

                /** @brief Returns whether a late-bound node reads words. */
                [[nodiscard]] bool reads_words() const noexcept
                {
                    return !words_.is_empty();
                }

                /** @brief Returns the words of the node at @p position, or null when it reads none. */
                [[nodiscard]] const std::uint64_t* words_for(std::size_t position) const noexcept
                {
                    return words_.words_for(position);
                }

                /**
                 * @brief Takes the controls of the late-bound nodes of @p order again, which a reuse
                 *        replaced; their words stay where they are.
                 * @pre @p order is the order this was built with.
                 */
                void rebind(const std::vector<Internal::Graph::Node*>& order);

                /**
                 * @brief Finalizes @p graph as the graph submit() replays, updatable when @p updatable.
                 * @throws What finalizing throws.
                 */
                void finalize(const ModifiableGraph& graph, bool updatable, Profile::Collector& collector);

                /**
                 * @brief Updates the finalized graph with @p graph, recorded in the same shape.
                 * @throws What updating throws.
                 */
                void update(const ModifiableGraph& graph, Profile::Collector& collector);

                /**
                 * @brief Submits a copy of the controls that changed since the last submission,
                 *        then the graph.
                 * @pre @p queue runs in order, and every submission goes to it.
                 * @throws What copying or submitting throws.
                 */
                void submit(sycl::queue& queue);

            private:
                WindowWords words_;                         /**< The words the nodes read. */
                std::optional<ExecutableGraph> executable_; /**< The finalized graph. */
        };

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
