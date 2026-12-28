/**************************************************************************/
/* node_emitters.cpp                                                      */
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
 * @file node_emitters.cpp
 * @brief Implements the functions that add a described node to the engine's graph.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#include "node_emitters.hpp"

#include <cstddef>
#include <cstdint>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/report/dispatch_width.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>
#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/submit_form.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/task/task_work.hpp>

#include <SushiRuntime/engine_handles/late_controls_access.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            using Internal::Graph::Node;
            using Internal::Graph::TaskGraph;

            static_assert(NodeOptions::K_MAX_PARAMETERS ==
                              Internal::Graph::TaskMetadata::K_MAX_PARAMS,
                          "NodeOptions carries as many parameters as the engine's node.");
            static_assert(K_NO_REGISTRATION == TaskGraph::K_NO_REGISTRATION,
                          "The surface and the engine name one value for no registration.");

            /** @brief Signature every kind's function has. */
            using Emitter = Node& (*)(TaskGraph&, const NodeDescription&,
                                      std::optional<std::uint32_t>);

            /** @brief Bakes a stated launch width on a node; K_WIDTH_UNKNOWN leaves it. */
            void bake_width(Node& node, std::size_t width) noexcept
            {
                if (width != ::SushiRuntime::K_WIDTH_UNKNOWN)
                    node.baked_width = width;
            }

            /** @brief Returns the engine's form of a described node's submission. */
            Internal::Graph::SubmitForm engine_form(SubmitForm form) noexcept
            {
                switch (form)
                {
                    case SubmitForm::Fixed:
                        return Internal::Graph::SubmitForm::Fixed;
                    case SubmitForm::LateWindow:
                        return Internal::Graph::SubmitForm::LateWindow;
                    case SubmitForm::DeviceSized:
                        return Internal::Graph::SubmitForm::DeviceSized;
                    case SubmitForm::StepBound:
                        break;
                }
                return Internal::Graph::SubmitForm::StepBound;
            }

            /** @brief Hands a State rule's node the live fields of a rule that has them. */
            void attach_live_fields(Node& node, const LiveFields& live)
            {
                if (live.reads != nullptr)
                    node.set_live_io(live.reads, live.writes);
            }

            /** @brief Adds a command group ordered by the regions it names. */
            Node& add_kernel(TaskGraph& backing_graph, const NodeDescription& description,
                             std::optional<std::uint32_t> registration)
            {
                Node& node = backing_graph.add_node(std::get<CommandGroupWork>(description.work),
                                                    description.reads, description.writes, {},
                                                    registration);
                bake_width(node, description.width);
                return node;
            }

            /** @brief Adds a command group that names no region, on the device it states. */
            Node& add_untracked(TaskGraph& backing_graph, const NodeDescription& description,
                                std::optional<std::uint32_t> registration)
            {
                Node& node = backing_graph.add_node(std::get<CommandGroupWork>(description.work),
                                                    std::vector<sycl::event>{}, registration);
                // A command group that states no device is placed by the compile's rule, else 0.
                if (description.device)
                    node.place_on(*description.device);
                bake_width(node, description.width);
                return node;
            }

            /** @brief Adds a task body that submits on the queue it is handed. */
            Node& add_task(TaskGraph& backing_graph, const NodeDescription& description,
                           std::optional<std::uint32_t> registration)
            {
                Node& node = backing_graph.add_task(Internal::Graph::TaskMetadata{},
                                                    description.reads, description.writes,
                                                    std::get<QueueWork>(description.work), {},
                                                    registration);
                // A task that states no device is placed by the owner of its memory.
                if (description.device)
                    node.place_on(*description.device);
                bake_width(node, description.width);
                return node;
            }

            /** @brief Adds a body run once on a worker thread. */
            Node& add_host(TaskGraph& backing_graph, const NodeDescription& description,
                           std::optional<std::uint32_t> registration)
            {
                Node& node = backing_graph.add_native(description.reads, description.writes,
                                                      std::get<WorkerWork>(description.work), {},
                                                      registration);
                bake_width(node, description.width);
                return node;
            }

            /** @brief Adds a State rule, ordered by the fields the State has at this build. */
            Node& add_state(TaskGraph& backing_graph, const NodeDescription& description,
                            std::optional<std::uint32_t> registration)
            {
                std::vector<BufferRegion> reads;
                std::vector<BufferRegion> writes;
                description.state_access(reads, writes);
                Node& node = backing_graph.add_node(std::get<CommandGroupWork>(description.work),
                                                    reads, writes, {}, registration);
                bake_width(node, description.width);
                attach_live_fields(node, description.live);
                return node;
            }

            /** @brief Adds a command group that carries per-step controls. */
            Node& add_dynamic(TaskGraph& backing_graph, const NodeDescription& description,
                              std::optional<std::uint32_t> registration)
            {
                Node& node = backing_graph.add_node(std::get<CommandGroupWork>(description.work),
                                                    description.reads, description.writes,
                                                    engine_controls(description.bindings), {},
                                                    registration);
                bake_width(node, description.width);
                return node;
            }

            /** @brief Adds a State rule that carries per-step controls. */
            Node& add_dynamic_state(TaskGraph& backing_graph, const NodeDescription& description,
                                    std::optional<std::uint32_t> registration)
            {
                std::vector<BufferRegion> reads;
                std::vector<BufferRegion> writes;
                description.state_access(reads, writes);
                Node& node = backing_graph.add_node(std::get<CommandGroupWork>(description.work),
                                                    reads, writes,
                                                    engine_controls(description.bindings), {},
                                                    registration);
                bake_width(node, description.width);
                attach_live_fields(node, description.live);
                return node;
            }

            /** @brief Signature of the function that gives a node of one kind new work. */
            using Rebinder = void (*)(Node&, const NodeDescription&);

            /** @brief Gives a command-group node the command group of a description. */
            void rebind_command_group(Node& node, const NodeDescription& description)
            {
                node.work = std::get<CommandGroupWork>(description.work);
            }

            /** @brief Gives a task node the queue body of a description. */
            void rebind_task(Node& node, const NodeDescription& description)
            {
                node.host_work = std::get<QueueWork>(description.work);
            }

            /** @brief Gives a host node the body of a description. */
            void rebind_host(Node& node, const NodeDescription& description)
            {
                node.native_work = std::get<WorkerWork>(description.work);
            }

            /** @brief Gives a State rule's node its command group and the live fields of a description. */
            void rebind_state(Node& node, const NodeDescription& description)
            {
                rebind_command_group(node, description);
                attach_live_fields(node, description.live);
            }

            /** @brief Gives a late-bound node its command group and the per-step controls of a description. */
            void rebind_dynamic(Node& node, const NodeDescription& description)
            {
                rebind_command_group(node, description);
                node.bindings_ = engine_controls(description.bindings);
            }

            /** @brief Gives a late-bound State rule's node its command group, controls and live fields. */
            void rebind_dynamic_state(Node& node, const NodeDescription& description)
            {
                rebind_dynamic(node, description);
                attach_live_fields(node, description.live);
            }

            /**
             * @brief Holds what the library does for one NodeKind: add a node, give it new work,
             *        and whether a plan may be kept for it.
             */
            struct KindRow
            {
                Emitter emit;             /**< Adds a node of the kind to a backing graph. */
                Rebinder rebind;          /**< Gives an added node the work of a description. */
                std::size_t work_index;   /**< The alternative of NodeDescription::work the kind reads. */
                bool late;                /**< Whether the kind carries per-step controls. */
                bool from_state;          /**< Whether the kind takes its regions from state_access. */
            };

            /** @brief One row per NodeKind, in the order of the enumerators. */
            constexpr KindRow K_KINDS[] = {
                {add_kernel, rebind_command_group, 0, false, false},
                {add_untracked, rebind_command_group, 0, false, false},
                {add_task, rebind_task, 1, false, false},
                {add_host, rebind_host, 2, false, false},
                {add_state, rebind_state, 0, false, true},
                {add_dynamic, rebind_dynamic, 0, true, false},
                {add_dynamic_state, rebind_dynamic_state, 0, true, true},
            };

            static_assert(std::size(K_KINDS) ==
                              static_cast<std::size_t>(NodeKind::DynamicState) + 1,
                          "Every NodeKind has one row in K_KINDS.");

            /** @brief Returns the row of a kind. */
            const KindRow& row_of(NodeKind kind) noexcept
            {
                return K_KINDS[static_cast<std::size_t>(kind)];
            }

            /**
             * @brief Returns whether a described node can be judged by shape: its
             *        fields are those its kind's row reads and rebinds.
             */
            bool judged(const NodeDescription& description) noexcept
            {
                const KindRow& row = row_of(description.kind);
                const bool late = description.bindings != nullptr;
                const bool from_state = static_cast<bool>(description.state_access);
                const bool live = description.live.reads != nullptr || description.live.writes != nullptr;
                return row.work_index == description.work.index() && late == row.late &&
                       from_state == row.from_state && (!live || row.from_state);
            }

            /**
             * @brief Clears what an offload coordinator's prepare() set on a node, so the next
             *        prepare() decides it again from the work the node now holds.
             */
            void forget_offload_decision(Node& node) noexcept
            {
                Internal::Graph::OffloadState* offload = node.offload_state();
                if (offload == nullptr)
                    return;
                offload->offloadable = false;
                offload->payload.reset();
                offload->rules.reset();
            }

            /** @brief Returns the regions a described node reads and writes at this build. */
            void regions_of(const NodeDescription& description, std::vector<BufferRegion>& reads,
                            std::vector<BufferRegion>& writes)
            {
                if (row_of(description.kind).from_state)
                {
                    description.state_access(reads, writes);
                    return;
                }
                reads = description.reads;
                writes = description.writes;
            }

            /**
             * @brief Returns whether a node's work is a body that submits on the queue it is
             *        handed.
             */
            bool is_queue_body(const Node& node) noexcept
            {
                return node.execution_mode() == Internal::Scheduler::Task::ExecutionMode::Host &&
                       node.submits_device_work();
            }

            /** @brief Returns whether two region lists name the same handles, offsets and lengths. */
            bool same_regions(const std::vector<BufferRegion>& kept,
                              const std::vector<BufferRegion>& given) noexcept
            {
                if (kept.size() != given.size())
                    return false;
                for (std::size_t i = 0; i < kept.size(); ++i)
                    if (kept[i].base != given[i].base || kept[i].offset != given[i].offset ||
                        kept[i].length != given[i].length)
                        return false;
                return true;
            }

            /** @brief Returns whether a kept text equals a stamped one; null equals only none. */
            bool same_text(const std::optional<std::string>& kept, const char* given) noexcept
            {
                if (given == nullptr)
                    return !kept.has_value();
                return kept.has_value() && *kept == given;
            }

            /** @brief Returns the kept form of a stamped text. */
            std::optional<std::string> kept_text(const char* given)
            {
                if (given == nullptr)
                    return std::nullopt;
                return std::string(given);
            }

            /** @brief Returns whether a kept split equals a stamped one; none equals only a null split. */
            bool same_split(const std::optional<NodeSplit>& kept, const NodeSplit* given) noexcept
            {
                if (given == nullptr)
                    return !kept.has_value();
                return kept.has_value() && *kept == *given;
            }

            /** @brief Returns whether the stamp parts of a shape equal a stamp. */
            bool same_stamp(const NodeShape& shape, const NodeStamp& stamp) noexcept
            {
                if (shape.parameter_count != stamp.parameter_count)
                    return false;
                for (std::size_t i = 0; i < stamp.parameter_count; ++i)
                    if (shape.parameters[i] != stamp.parameters[i])
                        return false;
                return same_text(shape.name, stamp.name) && same_text(shape.origin, stamp.origin) &&
                       shape.operation == stamp.operation &&
                       shape.placement_class == stamp.placement_class &&
                       shape.placement_key == stamp.placement_key &&
                       shape.determinism == stamp.determinism && shape.cost == stamp.cost &&
                       shape.orders_after_dependencies == stamp.orders_after_dependencies &&
                       shape.submits_fixed_work == stamp.submits_fixed_work &&
                       shape.stamp_width == stamp.width && same_split(shape.split, stamp.split.get());
            }
        } // namespace

        Internal::Graph::Node& add_described_node(Internal::Graph::TaskGraph& backing_graph,
                                                  const NodeDescription& description,
                                                  std::optional<std::uint32_t> registration)
        {
            Internal::Graph::Node& node = row_of(description.kind).emit(backing_graph, description,
                                                                         registration);
            node.host_form = description.host_form;
            node.submit_form = engine_form(description.submit_form);
            node.capture_fingerprint = description.fingerprint;
            node.kernel_addressing = description.rebindable
                ? Internal::Graph::KernelAddressing::Rebindable
                : Internal::Graph::KernelAddressing::FixedToHome;
            return node;
        }

        void attach_kernel_pointers(Internal::Graph::Node& node, const NodeDescription& description,
                                    const HandleHomeReader& handles,
                                    std::size_t device_count)
        {
            if (description.pointer_handles.empty())
                return;
            std::vector<Internal::Graph::KernelPointerSlot> slots;
            slots.reserve(description.pointer_handles.size());
            for (std::size_t index = 0; index < description.pointer_handles.size(); ++index)
            {
                const GlobalHandle handle = description.pointer_handles[index];
                // A task bound by handle records no home address; the directory gives it.
                if (index < description.pointer_homes.size())
                    slots.push_back(Internal::Graph::make_kernel_pointer_slot(
                        handles, handle, description.pointer_homes[index], device_count));
                else
                    slots.push_back(
                        Internal::Graph::make_kernel_pointer_slot(handles, handle, device_count));
            }
            node.kernel_pointers_ =
                std::make_unique<Internal::Graph::KernelPointers>(std::move(slots), handles);
        }

        void apply_stamp(const NodeStamp& stamp, Internal::Graph::Node& node) noexcept
        {
            if (stamp.name != nullptr)
                node.metadata.name = stamp.name;
            node.metadata.origin = stamp.origin;
            if (stamp.operation.is_named())
                node.metadata.op_id = stamp.operation;
            if (stamp.placement_class.is_named())
                node.metadata.placement_class = stamp.placement_class;
            if (stamp.placement_key.has_value())
                node.metadata.placement_key = stamp.placement_key;
            if (stamp.determinism != Determinism::Unstated)
                node.metadata.determinism = stamp.determinism;
            node.metadata.cost = stamp.cost;
            node.metadata.orders_after_dependencies = stamp.orders_after_dependencies;
            // The promise is about a queue body; every other kind's verb states its own form.
            if (stamp.submits_fixed_work && is_queue_body(node))
                node.submit_form = Internal::Graph::SubmitForm::Fixed;
            node.declared_split = stamp.split;
            for (std::size_t i = 0; i < stamp.parameter_count; ++i)
                node.metadata.set_param<std::uint64_t>(static_cast<int>(i), stamp.parameters[i]);
            if (stamp.width != ::SushiRuntime::K_WIDTH_UNKNOWN)
                node.baked_width = stamp.width;
        }

        NodeShape shape_of(const NodeDescription& description, const NodeStamp& stamp)
        {
            NodeShape shape;
            shape.judged = judged(description);
            shape.kind = description.kind;
            shape.has_host_form = static_cast<bool>(description.host_form);
            shape.submit_form = description.submit_form;
            shape.rebindable = description.rebindable;
            shape.width = description.width;
            shape.device = description.device;
            if (shape.judged)
                regions_of(description, shape.reads, shape.writes);
            else
            {
                shape.reads = description.reads;
                shape.writes = description.writes;
            }
            const Internal::Graph::LateBindings* controls = engine_controls(description.bindings.get());
            shape.has_bindings = controls != nullptr;
            if (controls != nullptr)
            {
                shape.device_count = controls->device_count;
                shape.device_count_index = controls->device_count_index;
                shape.device_base = controls->device_base;
                shape.device_base_index = controls->device_base_index;
            }
            shape.has_live_reads = description.live.reads != nullptr;
            shape.has_live_writes = description.live.writes != nullptr;
            shape.pointer_handles = description.pointer_handles;
            shape.pointer_homes = description.pointer_homes;
            shape.name = kept_text(stamp.name);
            shape.origin = kept_text(stamp.origin);
            shape.operation = stamp.operation;
            shape.placement_class = stamp.placement_class;
            shape.placement_key = stamp.placement_key;
            shape.determinism = stamp.determinism;
            shape.cost = stamp.cost;
            shape.orders_after_dependencies = stamp.orders_after_dependencies;
            shape.submits_fixed_work = stamp.submits_fixed_work;
            shape.stamp_width = stamp.width;
            shape.parameters = stamp.parameters;
            shape.parameter_count = stamp.parameter_count;
            if (stamp.split != nullptr)
                shape.split = *stamp.split;
            return shape;
        }

        bool has_shape(const NodeShape& shape, const NodeDescription& description,
                       const NodeStamp& stamp, ShapeScratch& scratch)
        {
            if (!shape.judged || !judged(description) || shape.kind != description.kind)
                return false;
            const Internal::Graph::LateBindings* controls = engine_controls(description.bindings.get());
            const bool same_controls = controls == nullptr
                ? !shape.has_bindings
                : shape.has_bindings && shape.device_count == controls->device_count &&
                  shape.device_count_index == controls->device_count_index &&
                  shape.device_base == controls->device_base &&
                  shape.device_base_index == controls->device_base_index;
            if (!same_controls || shape.has_live_reads != (description.live.reads != nullptr) ||
                shape.has_live_writes != (description.live.writes != nullptr))
                return false;
            const std::vector<BufferRegion>* reads = &description.reads;
            const std::vector<BufferRegion>* writes = &description.writes;
            if (row_of(description.kind).from_state)
            {
                // The kept lists' sizes reserve the scratch, so an equal State allocates nothing here.
                scratch.reads.clear();
                scratch.writes.clear();
                scratch.reads.reserve(shape.reads.size());
                scratch.writes.reserve(shape.writes.size());
                description.state_access(scratch.reads, scratch.writes);
                reads = &scratch.reads;
                writes = &scratch.writes;
            }
            return
                   shape.has_host_form == static_cast<bool>(description.host_form) &&
                   shape.submit_form == description.submit_form &&
                   shape.rebindable == description.rebindable &&
                   shape.width == description.width && shape.device == description.device &&
                   same_regions(shape.reads, *reads) && same_regions(shape.writes, *writes) &&
                   shape.pointer_handles == description.pointer_handles &&
                   shape.pointer_homes == description.pointer_homes &&
                   same_stamp(shape, stamp);
        }

        void rebind_described_node(Internal::Graph::Node& node, const NodeDescription& description)
        {
            row_of(description.kind).rebind(node, description);
            node.host_form = description.host_form;
            node.capture_fingerprint = description.fingerprint;
            node.kernel_pointers_.reset();
            forget_offload_decision(node);
        }

        void release_described_work(Internal::Graph::Node& node) noexcept
        {
            node.bindings_.reset();
            forget_offload_decision(node);
            if (Internal::Graph::OffloadState* offload = node.offload_state())
            {
                offload->live_reads.reset();
                offload->live_writes.reset();
            }
            node.work = nullptr;
            node.host_work = nullptr;
            node.checked_host_work = nullptr;
            node.native_work = nullptr;
            node.host_form = nullptr;
            node.capture_fingerprint = CaptureFingerprint();
            node.kernel_pointers_.reset();
        }
    } // namespace Detail
} // namespace SushiRuntime
