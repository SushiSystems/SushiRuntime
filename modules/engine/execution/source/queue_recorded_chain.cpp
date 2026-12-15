/**************************************************************************/
/* queue_recorded_chain.cpp                                               */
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
 * @file queue_recorded_chain.cpp
 * @brief Implements QueueRecordedChain, a plan recorded on one lane through an in-order queue.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include "queue_recorded_chain.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/task_submission.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::Node;

            /** @brief Records into a command graph on a private queue and ends the recording on every path. */
            class RecordingScope
            {
                public:
                    /** @brief Starts recording @p queue into @p graph. */
                    RecordingScope(ModifiableGraph& graph, sycl::queue& queue) : graph_(graph), queue_(queue)
                    {
                        graph_.begin_recording(queue_);
                    }

                    /** @brief Ends the recording unless end() already did; a failure is logged. */
                    ~RecordingScope()
                    {
                        if (ended_)
                            return;
                        const Result<void> ended = SYCL::translate_exceptions([this]() { graph_.end_recording(queue_); });
                        if (!ended)
                            SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                                        "Ending a failed recording threw: {}; its private queue is dropped.",
                                        ended.error().message);
                    }

                    RecordingScope(const RecordingScope&) = delete;
                    RecordingScope& operator=(const RecordingScope&) = delete;
                    RecordingScope(RecordingScope&&) = delete;
                    RecordingScope& operator=(RecordingScope&&) = delete;

                    /** @brief Ends the recording; what it throws reaches the caller. */
                    void end()
                    {
                        ended_ = true;
                        graph_.end_recording(queue_);
                    }

                private:
                    ModifiableGraph& graph_; /**< The graph recorded into. */
                    sycl::queue& queue_;     /**< The private queue recorded. */
                    bool ended_ = false;     /**< Whether end() ran. */
            };
        } // namespace

        QueueRecordedChain::QueueRecordedChain(const sycl::queue& queue, const std::vector<Node*>& order,
                                               std::size_t copies, Profile::Collector& collector)
            : copies_(copies), captures_(order), executable_(queue, order)
        {
            SR_ASSERT(copies_ == 1 || (copies_ > 1 && !executable_.reads_words()),
                      "Only a plan that reads no host words records several steps.");

            sycl::queue recording(queue.get_context(), queue.get_device(),
                                  sycl::property_list{sycl::property::queue::in_order{}});
            ModifiableGraph graph(queue.get_context(), queue.get_device());
            {
                SR_ZONE(collector, "chain.record");
                RecordingScope scope(graph, recording);
                // The in-order queue orders each node, and each copy, after the one before it.
                for (std::size_t copy = 0; copy < copies_; ++copy)
                    for (std::size_t position = 0; position < order.size(); ++position)
                    {
                        const WordsLoan loan(*order[position], executable_.words_for(position));
                        // replay_refusal() keeps host bodies out of a recording, so no error returns.
                        static_cast<void>(Internal::Graph::submit_task(recording, *order[position], nullptr, nullptr).value());
                    }
                scope.end();
            }
            executable_.finalize(graph, false, collector);
        }

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
