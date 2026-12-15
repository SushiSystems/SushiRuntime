/**************************************************************************/
/* replay_executable.cpp                                                  */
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
 * @file replay_executable.cpp
 * @brief Implements ReplayExecutable and WordsLoan, the finalized side of a recording.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include "replay_executable.hpp"

#if SR_HAS_SYCL_GRAPH

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <new>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/profile/profile.hpp>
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

            /** @brief Marks a position whose node reads no host words. */
            constexpr std::uint32_t K_NO_WINDOW = std::numeric_limits<std::uint32_t>::max();
        } // namespace

        ReplayExecutable::ReplayExecutable(const sycl::queue& queue, const std::vector<Node*>& order)
            : context_(queue.get_context()), window_of_(order.size(), K_NO_WINDOW)
        {
            rebind(order);
            if (windows_.empty())
                return;
            words_ = sycl::malloc_host<std::uint64_t>(windows_.size() * LateBindings::K_REPLAY_WORDS, context_);
            if (words_ == nullptr)
                throw std::bad_alloc();
        }

        ReplayExecutable::~ReplayExecutable()
        {
            if (words_ != nullptr)
                sycl::free(words_, context_);
        }

        std::uint64_t* ReplayExecutable::words_for(std::size_t position) const noexcept
        {
            const std::uint32_t window = window_of_[position];
            return window == K_NO_WINDOW ? nullptr : words_ + std::size_t{window} * LateBindings::K_REPLAY_WORDS;
        }

        void ReplayExecutable::rebind(const std::vector<Node*>& order)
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

        void ReplayExecutable::finalize(const ModifiableGraph& graph, bool updatable, Profile::Collector& collector)
        {
            SR_ZONE(collector, "chain.finalize");
            if (updatable)
                executable_.emplace(graph.finalize({GraphExtension::property::graph::updatable{}}));
            else
                executable_.emplace(graph.finalize());
        }

        void ReplayExecutable::update(const ModifiableGraph& graph, Profile::Collector& collector)
        {
            SR_ZONE(collector, "chain.update");
            executable_->update(graph);
        }

        void ReplayExecutable::submit(sycl::queue& queue)
        {
            if (windows_.empty())
            {
                GraphExtension::execute_graph(queue, *executable_);
                return;
            }

            // The words of the replay in flight are read on the device; they change only after it.
            if (in_flight_)
                in_flight_->wait_and_throw();
            write_words();
            in_flight_ = queue.ext_oneapi_graph(*executable_);
        }

        void ReplayExecutable::write_words() noexcept
        {
            for (std::size_t window = 0; window < windows_.size(); ++window)
            {
                const LateBindings& bindings = *windows_[window];
                std::uint64_t* words = words_ + window * LateBindings::K_REPLAY_WORDS;
                words[LateBindings::K_REPLAY_WORD_ENABLED] = bindings.enabled.load(std::memory_order_relaxed) ? 1u : 0u;
                words[LateBindings::K_REPLAY_WORD_COUNT] =
                    static_cast<std::uint64_t>(bindings.count.load(std::memory_order_relaxed));
                words[LateBindings::K_REPLAY_WORD_BASE] =
                    static_cast<std::uint64_t>(bindings.base.load(std::memory_order_relaxed));
            }
        }

        WordsLoan::WordsLoan(Node& node, std::uint64_t* words) noexcept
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

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
