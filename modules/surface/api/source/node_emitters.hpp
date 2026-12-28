/**************************************************************************/
/* node_emitters.hpp                                                      */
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
 * @file node_emitters.hpp
 * @brief Declares the functions that add a described node to the engine's graph.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/api/detail/node_description.hpp>
#include <SushiRuntime/api/detail/node_stamp.hpp>
#include <SushiRuntime/core/determinism.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/placement_class.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/report/dispatch_width.hpp>
#include <SushiRuntime/graph/task_graph.hpp>
#include <SushiRuntime/handle/handle_home_reader.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Adds one described node to a backing graph, by the function of its kind.
         * @param registration Index to stamp on the node; none draws a fresh one.
         * @return The node added; the graph owns it.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        SUSHIRUNTIME_API Internal::Graph::Node&
        add_described_node(Internal::Graph::TaskGraph& backing_graph,
                           const NodeDescription& description,
                           std::optional<std::uint32_t> registration);

        /**
         * @brief Gives a node the table of its kernel's pointers, which each dispatch binds on
         *        the node's device; a node with no pointer gets none.
         * @param handles The directory the pointers resolve through; outlives the node.
         * @param device_count Devices of the runtime.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        SUSHIRUNTIME_API void attach_kernel_pointers(Internal::Graph::Node& node,
                                                     const NodeDescription& description,
                                                     const HandleHomeReader& handles,
                                                     std::size_t device_count);

        /**
         * @brief Writes on a node what the caller stated and leaves the rest as it is.
         * @param node A node of a graph that has not been compiled.
         */
        SUSHIRUNTIME_API void apply_stamp(const NodeStamp& stamp,
                                          Internal::Graph::Node& node) noexcept;

        /**
         * @brief Holds what a plan build reads of one described node to decide its structure.
         *
         * Every field add_described_node(), an emitter, apply_stamp() or attach_kernel_pointers()
         * copies into a node is either here or is the work rebind_described_node() replaces.
         * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
         */
        struct NodeShape
        {
            /** @brief False for a node the comparison does not judge; such a node never matches. */
            bool judged = false;

            NodeKind kind = NodeKind::Kernel;                    /**< How the node was added. */
            bool has_host_form = false;                          /**< Whether a host form was given. */
            SubmitForm submit_form = SubmitForm::StepBound;      /**< What a recorded command graph may keep. */
            bool rebindable = false;                             /**< Whether every address comes from the pointer table. */
            std::size_t width = K_WIDTH_UNKNOWN;                 /**< Width the description bakes. */
            std::optional<std::size_t> device;                   /**< Device an Untracked or Task node states. */
            std::vector<BufferRegion> reads;                     /**< Regions read; a State kind's as its state_access gave them. */
            std::vector<BufferRegion> writes;                    /**< Regions written; a State kind's as its state_access gave them. */
            bool has_bindings = false;                           /**< Whether the node carries per-step controls. */
            const std::uint32_t* device_count = nullptr;         /**< Word buffer of a count read on the device. */
            std::size_t device_count_index = 0;                  /**< Element of device_count holding the count. */
            const std::uint32_t* device_base = nullptr;          /**< Word buffer of a base read on the device. */
            std::size_t device_base_index = 0;                   /**< Element of device_base holding the base. */
            bool has_live_reads = false;                         /**< Whether a State rule lists live reads. */
            bool has_live_writes = false;                        /**< Whether a State rule lists live writes. */
            std::vector<GlobalHandle> pointer_handles;           /**< Buffer of each kernel pointer. */
            std::vector<void*> pointer_homes;                    /**< Home address of each kernel pointer. */
            std::optional<std::string> name;                     /**< Stamped name; none when the stamp names none. */
            std::optional<std::string> origin;                   /**< Stamped origin; none when the stamp states none. */
            OperationID operation;                               /**< Stamped operation. */
            PlacementClass placement_class;                      /**< Stamped placement class. */
            std::optional<std::uint64_t> placement_key;          /**< Stamped placement key. */
            Determinism determinism = Determinism::Unstated;     /**< Stamped determinism. */
            std::optional<NodeCost> cost;                        /**< Stamped cost. */
            bool orders_after_dependencies = false;              /**< Stamped ordering promise. */
            /** @brief Stamped promise of the same work at every run. */
            bool submits_fixed_work = false;
            std::size_t stamp_width = K_WIDTH_UNKNOWN;           /**< Width the stamp bakes. */
            std::array<std::uint64_t, K_MAX_NODE_PARAMETERS> parameters{}; /**< Stamped parameters. */
            std::size_t parameter_count = 0;                     /**< How many parameters are stamped. */
            std::optional<NodeSplit> split;                      /**< Stamped split, a copy with no capture; none when the stamp states none. */
        };

        /**
         * @brief Holds the region lists a comparison fills from a State rule; their capacity is
         *        kept, so a comparison of an equal shape allocates nothing after the first.
         */
        struct ShapeScratch
        {
            std::vector<BufferRegion> reads;  /**< Regions a State rule reads now. */
            std::vector<BufferRegion> writes; /**< Regions a State rule writes now. */
        };

        /**
         * @brief Returns the shape of one described node.
         *
         * A node with a work alternative its kind does not read is not judged; a declared split is
         * part of the shape and compared field by field.
         * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
         */
        SUSHIRUNTIME_API NodeShape shape_of(const NodeDescription& description,
                                            const NodeStamp& stamp);

        /**
         * @brief Returns whether a described node has a kept shape.
         *
         * A State rule's regions are read into scratch, which holds the capacity of the kept lists.
         * @return False when either side is not judged or any part differs.
         * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
         */
        SUSHIRUNTIME_API bool has_shape(const NodeShape& shape, const NodeDescription& description,
                                        const NodeStamp& stamp, ShapeScratch& scratch);

        /**
         * @brief Gives a node the work of a description of the shape it was built from.
         *
         * Replaces work, host form, controls and live fields, clears what a coordinator
         * prepared, and drops the kernel pointer table for attach_kernel_pointers().
         * @pre has_shape() is true for the node's kept shape and description.
         * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
         */
        SUSHIRUNTIME_API void rebind_described_node(Internal::Graph::Node& node,
                                                    const NodeDescription& description);

        /**
         * @brief Frees the work, the host form and the kernel pointer table of a node, and with
         *        them every operand the work captured; the node keeps its place in the plan.
         * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
         */
        SUSHIRUNTIME_API void release_described_work(Internal::Graph::Node& node) noexcept;
    } // namespace Detail
} // namespace SushiRuntime
