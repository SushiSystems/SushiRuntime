/**************************************************************************/
/* recorder_shape.hpp                                                     */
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
 * @file recorder_shape.hpp
 * @brief Declares RecorderShape, which compares a Recorder with a kept shape and rebinds a plan.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/api/detail/node_spec.hpp>
#include <SushiRuntime/api/detail/recorded_nodes.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/task/node.hpp>

#include "node_emitters.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Reads a Recorder's nodes to keep their shape, compare it and rebind a kept plan.
         * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
         */
        struct RecorderShape
        {
            /**
             * @brief Returns whether a recorder holds a kept shape, comparing to the first difference.
             * @param shapes The shape of each node of the kept recording, in recording order.
             * @param rules The rule of each kept node.
             * @param rule_names The name of each rule of the kept recording; none for the default.
             * @param scratch Region lists a State rule is read into; the cache keeps them.
             * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
             */
            static bool has_shape(const Recorder& recorder, const std::vector<NodeShape>& shapes,
                                  const std::vector<std::uint32_t>& rules,
                                  const std::vector<std::optional<std::string>>& rule_names,
                                  ShapeScratch& scratch)
            {
                const RecordedNodes recorded = recorder.recorded_nodes();
                if (recorded.specs.size() != shapes.size() ||
                    recorded.rule_names.size() != rule_names.size())
                    return false;
                for (std::size_t rule = 0; rule < rule_names.size(); ++rule)
                {
                    const char* name = recorded.rule_names[rule];
                    const std::optional<std::string>& kept = rule_names[rule];
                    if ((name == nullptr) != !kept.has_value() || (name != nullptr && *kept != name))
                        return false;
                }
                for (std::size_t node = 0; node < shapes.size(); ++node)
                {
                    const NodeSpec& spec = recorded.specs[node];
                    if (spec.rule != rules[node] ||
                        !Detail::has_shape(shapes[node], spec.description, spec.stamp, scratch))
                        return false;
                }
                return true;
            }

            /**
             * @brief Returns the shape of every node and the name of every rule a recorder holds.
             * @param shapes Receives one shape per node, in recording order.
             * @param rules Receives the rule of each node.
             * @param rule_names Receives one name per rule; none for the default.
             */
            static void keep_shape(const Recorder& recorder, std::vector<NodeShape>& shapes,
                                   std::vector<std::uint32_t>& rules,
                                   std::vector<std::optional<std::string>>& rule_names)
            {
                const RecordedNodes recorded = recorder.recorded_nodes();
                shapes.reserve(recorded.specs.size());
                rules.reserve(recorded.specs.size());
                for (const NodeSpec& spec : recorded.specs)
                {
                    shapes.push_back(shape_of(spec.description, spec.stamp));
                    rules.push_back(spec.rule);
                }
                rule_names.reserve(recorded.rule_names.size());
                for (const char* name : recorded.rule_names)
                    rule_names.push_back(name != nullptr ? std::optional<std::string>(name)
                                                         : std::nullopt);
            }

            /**
             * @brief Gives every node of a kept plan the work of the recorder's node at its
             *        position, and the names and kernel pointers that node carries.
             * @param node_at Called as node_at(position); returns the plan's node recorded there.
             * @pre has_shape() returned true for recorder and the plan's kept shape.
             * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
             */
            template <class NodeAt>
            static void rebind(const Recorder& recorder, NodeAt&& node_at)
            {
                const RecordedNodes recorded = recorder.recorded_nodes();
                for (std::size_t position = 0; position < recorded.specs.size(); ++position)
                {
                    const NodeSpec& spec = recorded.specs[position];
                    Internal::Graph::Node& node = node_at(position);
                    rebind_described_node(node, spec.description);
                    // clear() freed the labels the old names pointed into; the new ones are equal.
                    const char* rule_name = recorded.rule_names[spec.rule];
                    if (spec.stamp.name != nullptr)
                        node.metadata.name = spec.stamp.name;
                    else if (rule_name != nullptr)
                        node.metadata.name = rule_name;
                    node.metadata.origin = spec.stamp.origin;
                    if (!spec.description.pointer_handles.empty())
                    {
                        Internal::Execution::RuntimeContext& context =
                            Internal::ContextAccess::context(recorded.context);
                        attach_kernel_pointers(node, spec.description,
                                               context.handle_ports().residency_reader,
                                               context.devices().count());
                    }
                }
            }
        };
    } // namespace Detail
} // namespace SushiRuntime
