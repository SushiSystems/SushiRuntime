/**************************************************************************/
/* window_words.cpp                                                       */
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
 * @file window_words.cpp
 * @brief Implements WindowWords and WordsLoan.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include "window_words.hpp"

#if SR_HAS_SYCL_GRAPH

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/submit_form.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::LateBindings;
            using Internal::Graph::Node;
            using Internal::Graph::SubmitForm;

            /** @brief Marks a position whose node reads no words. */
            constexpr std::uint32_t K_NO_WINDOW = std::numeric_limits<std::uint32_t>::max();
        } // namespace

        WindowWords::WindowWords(const sycl::queue& queue, const std::vector<Node*>& order)
            : window_of_(order.size(), K_NO_WINDOW),
              device_(nullptr, WordsFree{queue.get_context()}),
              blocks_(nullptr, WordsFree{queue.get_context()})
        {
            rebind(order);
            if (windows_.empty())
                return;
            gathered_.resize(step_words());
            copies_.resize(K_BLOCKS);
            device_.reset(sycl::malloc_device<std::uint64_t>(step_words(), queue));
            blocks_.reset(sycl::malloc_host<std::uint64_t>(K_BLOCKS * step_words(), queue));
            if (device_ == nullptr || blocks_ == nullptr)
                throw std::bad_alloc();
        }

        const std::uint64_t* WindowWords::words_for(std::size_t position) const noexcept
        {
            const std::uint32_t window = window_of_[position];
            return window == K_NO_WINDOW
                       ? nullptr
                       : device_.get() + std::size_t{window} * LateBindings::K_REPLAY_WORDS;
        }

        void WindowWords::rebind(const std::vector<Node*>& order)
        {
            windows_.clear();
            for (std::size_t position = 0; position < order.size(); ++position)
            {
                if (order[position]->submit_form != SubmitForm::LateWindow)
                    continue;
                window_of_[position] = static_cast<std::uint32_t>(windows_.size());
                windows_.push_back(order[position]->bindings_);
            }
        }

        void WindowWords::upload(sycl::queue& queue)
        {
            if (windows_.empty())
                return;
            gather();
            if (gathered_ == uploaded_)
                return;
            // The copy that last left this block reads it until it has run.
            copies_[next_].wait_and_throw();
            std::uint64_t* const block = blocks_.get() + next_ * step_words();
            std::copy(gathered_.begin(), gathered_.end(), block);
            copies_[next_] =
                queue.memcpy(device_.get(), block, step_words() * sizeof(std::uint64_t));
            uploaded_ = gathered_;
            next_ = (next_ + 1) % K_BLOCKS;
        }

        std::size_t WindowWords::step_words() const noexcept
        {
            return windows_.size() * LateBindings::K_REPLAY_WORDS;
        }

        void WindowWords::gather() noexcept
        {
            std::uint64_t* words = gathered_.data();
            for (const std::shared_ptr<LateBindings>& window : windows_)
            {
                words[LateBindings::K_REPLAY_WORD_ENABLED] =
                    window->enabled.load(std::memory_order_relaxed) ? 1u : 0u;
                words[LateBindings::K_REPLAY_WORD_COUNT] =
                    static_cast<std::uint64_t>(window->count.load(std::memory_order_relaxed));
                words[LateBindings::K_REPLAY_WORD_BASE] =
                    static_cast<std::uint64_t>(window->base.load(std::memory_order_relaxed));
                words += LateBindings::K_REPLAY_WORDS;
            }
        }

        WordsLoan::WordsLoan(Node& node, const std::uint64_t* words) noexcept
            : bindings_(words != nullptr ? node.bindings_.get() : nullptr)
        {
            if (bindings_ != nullptr)
                bindings_->replay_words = words;
        }

        WordsLoan::~WordsLoan()
        {
            if (bindings_ != nullptr)
                bindings_->replay_words = nullptr;
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
