/**************************************************************************/
/* fold_node.hpp                                                          */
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
 * @file fold_node.hpp
 * @brief Declares the fold node of a split node: the graph node that runs JoinKind::Fold after the parts.
 * @see modules/engine/coherence/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Returns whether @p node runs the fold of a split node's parts. */
        [[nodiscard]] SUSHIRUNTIME_API bool is_fold_node(const Graph::Node& node) noexcept;

        /** @brief Returns whether @p node is cut into parts whose split folds, and so runs before a fold node. */
        [[nodiscard]] SUSHIRUNTIME_API bool needs_fold_node(const Graph::Node& node) noexcept;

        /**
         * @brief Returns the fold node an earlier splice linked after @p split_node, or null when there is none.
         * @pre needs_fold_node(split_node).
         */
        [[nodiscard]] SUSHIRUNTIME_API Graph::Node* linked_fold_node(const Graph::Node& split_node) noexcept;

        /**
         * @brief Builds the fold node of @p split_node, not yet linked: it runs the split's fold over the whole
         *        axis on the device its parts join on (join_device_of()), reads every byte the node reads or writes
         *        and writes every byte the node writes.
         * @pre needs_fold_node(split_node) and join_device_of(split_node) holds a device.
         */
        [[nodiscard]] SUSHIRUNTIME_API sushi_ptr<Graph::Node> make_fold_node(const Graph::Node& split_node);

        /**
         * @brief Points @p fold at the parts @p split_node holds now: the device they join on and their bytes.
         * @pre is_fold_node(fold), needs_fold_node(split_node) and join_device_of(split_node) holds a device.
         */
        SUSHIRUNTIME_API void refresh_fold_node(const Graph::Node& split_node, Graph::Node& fold);

        /**
         * @brief Puts @p fold between @p split_node and its successors, and makes @p split_node submit its parts alone.
         * @pre @p fold came from make_fold_node(split_node) and is not linked; neither node was dispatched.
         */
        SUSHIRUNTIME_API void link_fold_node(Graph::Node& split_node, Graph::Node& fold);
    } // namespace Internal::Coherence
} // namespace SushiRuntime
