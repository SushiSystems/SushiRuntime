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
 * @brief Declares ReplayExecutable, a finalized recording and the host words its nodes read.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/task/late_bindings.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Holds a plan's finalized command graph and the host words its late-bound nodes
         *        read, and submits it with no event unless a step's words must wait for the last.
         * @see modules/engine/execution/source/chain_replay.md
         */
        class ReplayExecutable final
        {
            public:
                /**
                 * @brief Allocates host words in @p queue's context for each late-bound node of @p order.
                 * @throws std::bad_alloc when the words cannot be allocated.
                 */
                ReplayExecutable(const sycl::queue& queue, const std::vector<Internal::Graph::Node*>& order);

                /** @brief Frees the host words; no replay of the graph is running. */
                ~ReplayExecutable();

                ReplayExecutable(const ReplayExecutable&) = delete;
                ReplayExecutable& operator=(const ReplayExecutable&) = delete;
                ReplayExecutable(ReplayExecutable&&) = delete;
                ReplayExecutable& operator=(ReplayExecutable&&) = delete;

                /** @brief Returns whether a late-bound node reads host words. */
                [[nodiscard]] bool reads_words() const noexcept
                {
                    return !windows_.empty();
                }

                /** @brief Returns the words of the node at @p position, or null when it reads none. */
                [[nodiscard]] std::uint64_t* words_for(std::size_t position) const noexcept;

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
                 * @brief Submits the graph with no event when no node reads host words, and
                 *        otherwise after the replay in flight, with the controls copied first.
                 * @pre Every submission goes to @p queue.
                 * @throws What waiting or submitting throws.
                 */
                void submit(sycl::queue& queue);

            private:
                /** @brief Copies each late-bound node's controls into its words. */
                void write_words() noexcept;

                sycl::context context_;                                       /**< The context the words are allocated in. */
                std::vector<std::shared_ptr<Internal::Graph::LateBindings>> windows_; /**< Controls of each late-bound node, in order. */
                std::vector<std::uint32_t> window_of_;                        /**< Each position's window, or none. */
                std::uint64_t* words_ = nullptr;                              /**< K_REPLAY_WORDS host-USM words per window. */
                std::optional<ExecutableGraph> executable_;                   /**< The finalized graph. */
                std::optional<sycl::event> in_flight_;                        /**< The last replay, kept when it reads words. */
        };

        /** @brief Hands a late-bound node its host words while it is recorded, and takes them back. */
        class WordsLoan final
        {
            public:
                /** @brief Points @p node's controls at @p words, when @p words is not null. */
                WordsLoan(Internal::Graph::Node& node, std::uint64_t* words) noexcept;

                /** @brief Leaves the controls with no words, so layer 1 lowers the node as before. */
                ~WordsLoan();

                WordsLoan(const WordsLoan&) = delete;
                WordsLoan& operator=(const WordsLoan&) = delete;
                WordsLoan(WordsLoan&&) = delete;
                WordsLoan& operator=(WordsLoan&&) = delete;

            private:
                Internal::Graph::LateBindings* bindings_; /**< The node's controls, or null when it reads no words. */
        };

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
