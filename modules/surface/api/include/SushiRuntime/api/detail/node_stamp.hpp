/**************************************************************************/
/* node_stamp.hpp                                                         */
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
 * @file node_stamp.hpp
 * @brief Declares NodeStamp, what a recorded node keeps of its NodeOptions.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/core/determinism.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/placement_class.hpp>
#include <SushiRuntime/report/dispatch_width.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief How many parameters one node carries. */
        inline constexpr std::size_t K_MAX_NODE_PARAMETERS = NodeOptions::K_MAX_PARAMETERS;

        /**
         * @brief Returns the refusal of more parameters than a node carries.
         * @return An InvalidGraph error naming the rule, or nothing for at most
         *         K_MAX_NODE_PARAMETERS.
         */
        [[nodiscard]] inline std::optional<Error> parameters_refusal(const NodeOptions& options,
                                                                     std::size_t rule)
        {
            const std::size_t given = options.parameters.size();
            if (given <= K_MAX_NODE_PARAMETERS)
                return std::nullopt;
            return Error{
                ErrorCode::InvalidGraph,
                "NodeOptions::parameters, rule " + std::to_string(rule) + ": " +
                    std::to_string(given) + " parameters were given and a node carries at most " +
                    std::to_string(K_MAX_NODE_PARAMETERS) + "; pass at most that many."};
        }

        /**
         * @brief Returns what a split breaks of the rules a recorded split keeps, or nothing.
         * @return A sentence naming the field and its fix, or nothing for a split that keeps them.
         */
        [[nodiscard]] inline std::optional<std::string> split_fault(const NodeSplit& split)
        {
            if (!split.operation.is_named())
                return std::string("the split names no operation to run a part; set NodeSplit::operation.");
            if (split.writes.empty())
                return std::string("the split writes no operand, so the runtime cannot tell which bytes "
                                   "each part writes; add an OperandMap to NodeSplit::writes.");
            if (split.grain == 0)
                return std::string("the split's grain is 0; set NodeSplit::grain to 1 or more.");
            if (split.join.kind == JoinKind::Fold && !split.join.fold.is_named())
                return std::string("the split folds its parts with no operation; set NodeSplit::join.fold.");
            if (split.parameters.size() > K_MAX_SPLIT_PARAMETERS)
                return "the split carries " + std::to_string(split.parameters.size()) +
                       " parameters and a split carries at most " + std::to_string(K_MAX_SPLIT_PARAMETERS) + ".";
            for (const std::vector<OperandMap>* operands : {&split.reads, &split.writes})
                for (const OperandMap& operand : *operands)
                    if (!operand.map.fits(split.extent))
                        return "the map of operand " + std::to_string(operand.operand) +
                               " gives a part of extent " + std::to_string(split.extent) +
                               " bytes past 2^64; shrink NodeSplit::extent or the map's offset and strides.";
            if (!split.cost.fits(split.extent))
                return "the cost of the whole extent " + std::to_string(split.extent) +
                       " passes 2^64; state NodeSplit::cost in larger units.";
            return std::nullopt;
        }

        /**
         * @brief Returns the refusal of a split that names no operation, writes no operand, has a
         *        zero grain, folds with no operation, carries too many parameters or overflows.
         * @return An InvalidArgument error naming the rule, or nothing for no split or a split
         *         that keeps them.
         */
        [[nodiscard]] inline std::optional<Error> split_refusal(const NodeOptions& options,
                                                                std::size_t rule)
        {
            if (options.split == nullptr)
                return std::nullopt;
            const std::optional<std::string> fault = split_fault(*options.split);
            if (!fault)
                return std::nullopt;
            return Error{ErrorCode::InvalidArgument,
                         "NodeOptions::split, rule " + std::to_string(rule) + ": " + *fault};
        }

        /**
         * @brief Holds what a recorded node keeps of its NodeOptions, with nothing borrowed
         *        from the caller.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        struct NodeStamp
        {
            /** @brief Builds the stamp that states nothing. */
            NodeStamp() noexcept = default;

            /**
             * @brief Copies the operation, placement, determinism, width and parameters of options.
             * @param owned_name The recorder's own copy of options.name, or null for none;
             *        valid until the recorder's clear(), which PlanCache::discard() follows.
             * @param owned_origin The recorder's own copy of options.origin, held the same way.
             * @pre parameters_refusal() and split_refusal() returned nothing for options.
             */
            NodeStamp(const NodeOptions& options, const char* owned_name,
                      const char* owned_origin = nullptr) noexcept
                : name(owned_name), origin(owned_origin), operation(options.operation),
                  placement_class(options.placement_class),
                  placement_key(options.placement_key), determinism(options.determinism),
                  cost(options.cost), split(options.split),
                  orders_after_dependencies(options.orders_after_dependencies),
                  submits_fixed_work(options.submits_fixed_work), width(options.width),
                  parameter_count(options.parameters.size())
            {
                for (std::size_t i = 0; i < parameter_count; ++i)
                    parameters[i] = options.parameters[i];
            }

            /** @brief Label the recorder owns, or null when the caller gave none. */
            const char* name = nullptr;

            /** @brief Origin the recorder owns, or null when the caller gave none. */
            const char* origin = nullptr;

            /** @brief Operation the caller named; a default id names none. */
            OperationID operation;

            /** @brief Placement class the caller named; a default class names none. */
            PlacementClass placement_class;

            /** @brief Placement key the caller gave, or none. */
            std::optional<std::uint64_t> placement_key;

            /** @brief Determinism contract the caller stated; a default stamp states none. */
            Determinism determinism = Determinism::Unstated;

            /** @brief Work per dispatch the caller stated; absent states none. */
            std::optional<NodeCost> cost;

            /** @brief Split the caller declared, shared with it; null for none. */
            std::shared_ptr<const NodeSplit> split;

            /** @brief Whether the caller promised a body that orders its work after its events. */
            bool orders_after_dependencies = false;

            /**
             * @brief Whether the caller promised a body that submits the same work at every run.
             */
            bool submits_fixed_work = false;

            /** @brief Launch width the caller stated, or K_WIDTH_UNKNOWN. */
            std::size_t width = K_WIDTH_UNKNOWN;

            /** @brief The first parameter_count entries are the caller's parameters. */
            std::array<std::uint64_t, K_MAX_NODE_PARAMETERS> parameters{};

            /** @brief How many entries of parameters the caller gave. */
            std::size_t parameter_count = 0;
        };
    } // namespace Detail
} // namespace SushiRuntime
