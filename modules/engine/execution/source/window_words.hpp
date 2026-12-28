/**************************************************************************/
/* window_words.hpp                                                       */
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
 * @file window_words.hpp
 * @brief Declares WindowWords, the device words a recording's late-bound kernels read.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <sycl/sycl.hpp>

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
         * @brief Keeps the enabled flag, count and base of each late-bound node of a recording in
         *        device memory, and copies a step's values there ahead of its replay. The host
         *        waits only for a copy a whole ring of host blocks behind the new one.
         * @pre No copy and no replay that reads the words is running when the object ends.
         * @see modules/engine/execution/source/chain_replay.md
         */
        class WindowWords final
        {
            public:
                /**
                 * @brief Allocates words on @p queue's device for each late-bound node of @p order.
                 * @throws std::bad_alloc when the words cannot be allocated.
                 */
                WindowWords(const sycl::queue& queue,
                            const std::vector<Internal::Graph::Node*>& order);

                /** @brief Returns whether no node of the order is late-bound. */
                [[nodiscard]] bool is_empty() const noexcept
                {
                    return windows_.empty();
                }

                /** @brief Returns the device words of the node at @p position, or null for none. */
                [[nodiscard]] const std::uint64_t* words_for(std::size_t position) const noexcept;

                /**
                 * @brief Takes the controls of the late-bound nodes of @p order again, which a
                 *        reuse replaced; their words stay where they are.
                 * @pre @p order is the order this was built with.
                 */
                void rebind(const std::vector<Internal::Graph::Node*>& order);

                /**
                 * @brief Submits one copy of the controls' current values to @p queue, or none when
                 *        the device holds them already.
                 * @pre @p queue runs in order, and every upload and every replay goes to it.
                 * @throws What waiting for a copy or submitting one throws.
                 */
                void upload(sycl::queue& queue);

            private:
                /** @brief Frees words on the context that owns them. */
                struct WordsFree
                {
                        sycl::context context; /**< The context the words were allocated in. */

                        /** @brief Frees @p words. */
                        void operator()(std::uint64_t* words) const
                        {
                            sycl::free(words, context);
                        }
                };

                /** @brief Owns USM words. */
                using OwnedWords = std::unique_ptr<std::uint64_t, WordsFree>;

                /** @brief Host blocks of the ring: the uploads that may be in flight at once. */
                static constexpr std::size_t K_BLOCKS = 32;

                /** @brief Returns how many words one step's values take. */
                [[nodiscard]] std::size_t step_words() const noexcept;

                /** @brief Writes each control's current value into gathered_. */
                void gather() noexcept;

                std::vector<std::uint32_t> window_of_; /**< Each position's window, or none. */
                std::vector<std::shared_ptr<Internal::Graph::LateBindings>>
                    windows_;                         /**< Controls of each late-bound node. */
                std::vector<std::uint64_t> gathered_; /**< The values of the step to come. */
                /** @brief The values last copied; empty before. */
                std::vector<std::uint64_t> uploaded_;
                OwnedWords device_;               /**< The device words the kernels read. */
                OwnedWords blocks_;               /**< K_BLOCKS host blocks copies leave from. */
                std::vector<sycl::event> copies_; /**< The last copy out of each block. */
                std::size_t next_ = 0;            /**< The block the next copy leaves from. */
        };

        /** @brief Hands a late-bound node its words while it is recorded, and takes them back. */
        class WordsLoan final
        {
            public:
                /** @brief Points @p node's controls at @p words, when @p words is not null. */
                WordsLoan(Internal::Graph::Node& node, const std::uint64_t* words) noexcept;

                /**
                 * @brief Leaves the controls with no words, so layer 1 lowers the node as before.
                 */
                ~WordsLoan();

                WordsLoan(const WordsLoan&) = delete;
                WordsLoan& operator=(const WordsLoan&) = delete;
                WordsLoan(WordsLoan&&) = delete;
                WordsLoan& operator=(WordsLoan&&) = delete;

            private:
                /** @brief The controls, or null for no words. */
                Internal::Graph::LateBindings* bindings_;
        };

    } // namespace Internal::Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
