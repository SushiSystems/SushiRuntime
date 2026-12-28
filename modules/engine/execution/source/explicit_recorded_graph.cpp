/**************************************************************************/
/* explicit_recorded_graph.cpp                                            */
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
 * @file explicit_recorded_graph.cpp
 * @brief Implements ExplicitRecordedGraph, a plan recorded node by node with its lanes' edges.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include "explicit_recorded_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/task/node.hpp>

#include "idle_kernel.hpp"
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

        ExplicitRecordedGraph::ExplicitRecordedGraph(Device::DeviceQueueSet& devices,
                                                     const sycl::queue& queue,
                                                     const std::vector<Node*>& order,
                                                     LanePlan lanes, std::size_t copies,
                                                     bool updatable, Profile::Collector& collector)
            : devices_(devices),
              device_(devices.device_of(queue).value()),
              recording_(queue.get_context(), queue.get_device()),
              lanes_(std::move(lanes)),
              ends_(lanes_.sinks()),
              copies_(copies),
              updatable_(updatable),
              collector_(collector),
              captures_(order),
              executable_(queue, order)
        {
            SR_ASSERT(copies_ == 1 || (copies_ > 1 && !executable_.reads_words()),
                      "Only a plan without a late-bound window records several steps.");
            SR_ASSERT(lanes_.lane_of.size() == order.size(), "A lane plan covers every node it records.");
            executable_.finalize(record(), updatable_, collector_);
        }

        bool ExplicitRecordedGraph::refresh()
        {
            if (!captures_.keep_kernels())
                return false;
            executable_.rebind(captures_.order());
            executable_.update(record(), collector_);
            captures_.retake();
            return true;
        }

        ReplayStatistics ExplicitRecordedGraph::statistics() const
        {
            ReplayStatistics recorded;
            recorded.layout = lanes_.layout;
            recorded.lanes = lanes_.lanes;
            recorded.edges = lanes_.edge_count();
            recorded.idle_kernels = (lanes_.opens_idle ? 1u : 0u) + (lanes_.closes_idle ? 1u : 0u);
            recorded.steps_per_launch = copies_;
            recorded.predicted_step_us = lanes_.predicted_ns / 1000.0;
            return recorded;
        }

        ModifiableGraph ExplicitRecordedGraph::record()
        {
            SR_ZONE(collector_, "chain.record");
            const std::vector<Node*>& order = captures_.order();
            ModifiableGraph graph(recording_.get_context(), recording_.get_device());
            RecordingScope scope(graph, recording_, devices_, device_);
            // A copy's roots run after the copy before it, the first copy's after the idle kernel.
            std::vector<sycl::event> copy_after;
            if (lanes_.opens_idle)
                copy_after.push_back(record_idle_kernel(recording_, {}));
            std::vector<std::vector<sycl::event>> done(order.size());
            for (std::size_t copy = 0; copy < copies_; ++copy)
            {
                for (const std::uint32_t position : lanes_.record_order)
                {
                    const span<const std::uint32_t> sources = lanes_.sources_of(position);
                    std::vector<sycl::event> after =
                        sources.empty() ? copy_after : std::vector<sycl::event>{};
                    for (const std::uint32_t source : sources)
                        after.insert(after.end(), done[source].begin(), done[source].end());
                    Node& node = *order[position];
                    const WordsLoan loan(node, executable_.words_for(position));
                    done[position] = record_node(graph, recording_, node, after);
                }
                copy_after.clear();
                for (const std::uint32_t position : ends_)
                    copy_after.insert(copy_after.end(), done[position].begin(),
                                      done[position].end());
            }
            if (lanes_.closes_idle)
                static_cast<void>(record_idle_kernel(recording_, copy_after));
            scope.end();
            return graph;
        }

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
