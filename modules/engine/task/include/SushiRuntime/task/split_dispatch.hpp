/**************************************************************************/
/* split_dispatch.hpp                                                     */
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
 * @file split_dispatch.hpp
 * @brief Declares SplitDispatchPart and dispatch_split(), which run a split node's parts and its join.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>
#include <SushiRuntime/task/part_runner.hpp>
#include <SushiRuntime/task/split_stage.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /** @brief Names one part of a split node and the executor it runs on. */
        struct SplitDispatchPart
        {
            PartExecutor executor;  /**< A queue of this machine or a device of a worker. */
            SplitPart part;         /**< Range of the axis and place in slice order. */
        };

        /** @brief Holds one part dispatch_split() submitted: where it ran, its range, its event and its submit time. */
        struct SubmittedPart
        {
            PartExecutor executor;       /**< Where the part ran. */
            SplitPart part;              /**< Range of the axis the part ran over. */
            sycl::event event;           /**< The part's own event. */
            std::uint64_t submit_ns = 0; /**< Reading of PartSubmissions::steady_now taken before the submit. */
        };

        /** @brief Collects the parts one dispatch submitted, for the part records the scheduler writes at reap. */
        struct PartSubmissions
        {
            std::function<std::uint64_t()> steady_now; /**< Returns the steady clock in nanoseconds; empty reads 0. */
            std::vector<SubmittedPart> parts;          /**< The parts in submit order; never the fold. */
        };

        /**
         * @brief Hands what @p stage names of @p split to @p runner, each command on its executor, waiting on nothing;
         *        @p submitted, when not null, receives every part that ends through an event, never the fold.
         * @param parts The parts in ascending range order, cut on the grain; for SplitStage::Join the fold's executor.
         * @param node Passed to the runner in each order; a counted part is counted on this node.
         * @return The node's event (the fold's, the join over the parts with an event, or a complete one); before
         *         any submit, InvalidArgument off the grain or the runner's reach error; else the first submit's.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<sycl::event>
        dispatch_split(const NodeSplit& split, span<const SplitDispatchPart> parts, span<const sycl::event> dependencies,
                       KernelPointers* pointers, PartRunner& runner, SplitStage stage = SplitStage::PartsAndJoin,
                       PartSubmissions* submitted = nullptr, Node* node = nullptr);
    } // namespace Internal::Graph
} // namespace SushiRuntime
