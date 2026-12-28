/**************************************************************************/
/* node_options.hpp                                                       */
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
 * @file node_options.hpp
 * @brief Declares NodeOptions, the optional settings of one recorded node.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>

#include <SushiRuntime/core/determinism.hpp>
#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/placement_class.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/report/dispatch_width.hpp>

namespace SushiRuntime
{
    /**
     * @brief Holds what a caller may state about a node beyond its launch and its access.
     * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
     */
    struct NodeOptions
    {
        /** @brief How many parameters one node carries. */
        static constexpr std::size_t K_MAX_PARAMETERS = 8;

        /** @brief Launch width stamped into the node's event records. */
        std::size_t width = K_WIDTH_UNKNOWN;

        /** @brief Label the node reports under; copied when the node is recorded. */
        std::string_view name = {};

        /** @brief Operation the node performs; a default id names none. */
        OperationID operation = {};

        /** @brief The caller's own operation the node belongs to, for a profile to name; copied when the node is recorded; empty states none. */
        std::string_view origin = {};

        /**
         * @brief Scalars carried with the node, at most K_MAX_PARAMETERS; copied when the
         *        node is recorded.
         * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
         */
        span<const std::uint64_t> parameters = {};

        /** @brief Group the node belongs to, for placement; a default class names none. */
        PlacementClass placement_class = {};

        /** @brief Index within the group, such as a replica or an island; 0 is a key too. */
        std::optional<std::uint64_t> placement_key = {};

        /** @brief Determinism contract the result carries; a default states none. */
        Determinism determinism = Determinism::Unstated;

        /** @brief Work one dispatch of the node does, as the caller counts it; absent states none. */
        std::optional<NodeCost> cost = {};

        /**
         * @brief Promises that a task's body submits all of its work after the events it is handed,
         *        reads no operand on the calling thread and returns the event that ends that work.
         * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
         */
        bool orders_after_dependencies = false;

        /**
         * @brief Promises that a task's body submits the same work to the queue it is handed at
         *        every run, waits for nothing and touches no operand on the calling thread. A
         *        replay records what the body submits once when it promises
         *        orders_after_dependencies too.
         * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
         */
        bool submits_fixed_work = false;

        /**
         * @brief How the node may be cut into parts the runtime places; null states no split.
         *
         * The node shares the declaration with the caller; a node without one carries a null pointer.
         * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
         */
        std::shared_ptr<const NodeSplit> split = {};
    };
} // namespace SushiRuntime
