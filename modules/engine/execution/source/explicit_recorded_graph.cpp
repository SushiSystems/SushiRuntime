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
#include <optional>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/task/dispatch_device.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::Node;

            /** @brief Adds a node that runs @p node's command group on @p device after @p after. */
            GraphNode add_node(ModifiableGraph& graph, const sycl::device& device, Node& node,
                               const std::vector<GraphNode>& after)
            {
                auto group = [&device, &node](sycl::handler& h)
                {
                    const Internal::Graph::DispatchDeviceScope scope(device);
                    node.execute(h);
                };
                if (after.empty())
                    return graph.add(group);
                return graph.add(group, {GraphExtension::property::node::depends_on(after)});
            }
        } // namespace

        ExplicitRecordedGraph::ExplicitRecordedGraph(const sycl::queue& queue, const std::vector<Node*>& order,
                                                     LanePlan lanes, std::size_t copies, bool updatable,
                                                     Profile::Collector& collector)
            : context_(queue.get_context()),
              device_(queue.get_device()),
              lanes_(std::move(lanes)),
              copies_(copies),
              updatable_(updatable),
              collector_(collector),
              captures_(order),
              executable_(queue, order)
        {
            SR_ASSERT(copies_ == 1 || (copies_ > 1 && !executable_.reads_words()),
                      "Only a plan that reads no host words records several steps.");
            SR_ASSERT(lanes_.lane_of.size() == order.size(), "A lane plan covers every node it records.");

            std::vector<bool> left(order.size(), false);
            for (const std::uint32_t source : lanes_.edge_sources)
                left[source] = true;
            for (std::size_t position = 0; position < order.size(); ++position)
            {
                if (!left[position])
                    ends_.push_back(static_cast<std::uint32_t>(position));
                if (lanes_.sources_of(position).empty())
                    ++starts_;
            }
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

        ModifiableGraph ExplicitRecordedGraph::record() const
        {
            SR_ZONE(collector_, "chain.record");
            const std::vector<Node*>& order = captures_.order();
            ModifiableGraph graph(context_, device_);
            std::vector<std::optional<GraphNode>> added(order.size());
            std::vector<GraphNode> copy_ends;
            std::vector<GraphNode> after;
            for (std::size_t copy = 0; copy < copies_; ++copy)
            {
                // A copy starts after the one before it ends; one empty node joins many ends to many starts.
                std::vector<GraphNode> copy_after = copy_ends;
                if (copy_ends.size() > 1 && starts_ > 1)
                    copy_after = {graph.add({GraphExtension::property::node::depends_on(copy_ends)})};
                for (const std::uint32_t position : lanes_.record_order)
                {
                    const span<const std::uint32_t> sources = lanes_.sources_of(position);
                    after.clear();
                    for (const std::uint32_t source : sources)
                        after.push_back(*added[source]);
                    if (sources.empty())
                        after.insert(after.end(), copy_after.begin(), copy_after.end());
                    Node& node = *order[position];
                    const WordsLoan loan(node, executable_.words_for(position));
                    added[position] = add_node(graph, device_, node, after);
                }
                copy_ends.clear();
                for (const std::uint32_t position : ends_)
                    copy_ends.push_back(*added[position]);
            }
            return graph;
        }

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
