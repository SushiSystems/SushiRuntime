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
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/task/node.hpp>

#include "node_recording.hpp"
#include "recording_scope.hpp"
#include "window_words.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::Node;
        } // namespace

        QueueRecordedChain::QueueRecordedChain(Device::DeviceQueueSet& devices,
                                               const sycl::queue& queue,
                                               const std::vector<Node*>& order, std::size_t copies,
                                               Profile::Collector& collector)
            : recording_(queue.get_context(), queue.get_device(),
                         sycl::property_list{sycl::property::queue::in_order{}}),
              copies_(copies),
              captures_(order),
              executable_(queue, order)
        {
            SR_ASSERT(copies_ == 1 || (copies_ > 1 && !executable_.reads_words()),
                      "Only a plan without a late-bound window records several steps.");

            ModifiableGraph graph(queue.get_context(), queue.get_device());
            {
                SR_ZONE(collector, "chain.record");
                RecordingScope scope(graph, recording_, devices, devices.device_of(queue).value());
                // The in-order queue orders each node, and each copy, after the one before it.
                for (std::size_t copy = 0; copy < copies_; ++copy)
                    for (std::size_t position = 0; position < order.size(); ++position)
                    {
                        const WordsLoan loan(*order[position], executable_.words_for(position));
                        static_cast<void>(record_node(graph, recording_, *order[position], {}));
                    }
                scope.end();
            }
            executable_.finalize(graph, false, collector);
        }

        ReplayStatistics QueueRecordedChain::statistics() const
        {
            const std::size_t nodes = captures_.order().size();
            ReplayStatistics recorded;
            recorded.layout = RecordedLayout::InOrderQueue;
            recorded.lanes = 1;
            recorded.edges = nodes == 0 ? 0 : nodes - 1;
            recorded.steps_per_launch = copies_;
            return recorded;
        }

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
