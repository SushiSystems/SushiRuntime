/**************************************************************************/
/* split_dispatch.cpp                                                     */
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
 * @file split_dispatch.cpp
 * @brief Defines dispatch_split().
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/task/split_dispatch.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        namespace
        {
            /** @brief Waits on each of @p events, never on a queue. */
            void wait_each(span<const sycl::event> events)
            {
                for (const sycl::event& event : events)
                {
                    sycl::event waited = event;
                    Internal::SYCL::wait_and_throw(waited);
                }
            }

            /** @brief Returns whether @p part starts on the grain and ends on it or at the extent. */
            [[nodiscard]] bool is_on_grain(const NodeSplit& split, const SplitPart& part) noexcept
            {
                if (split.grain == 0)
                    return false;
                return part.begin % split.grain == 0 && (part.end % split.grain == 0 || part.end == split.extent);
            }

            /** @brief Returns InvalidArgument naming the first part of @p parts off the grain, or nothing. */
            [[nodiscard]] Result<void> check_grain(const NodeSplit& split, span<const SplitDispatchPart> parts)
            {
                for (const SplitDispatchPart& entry : parts)
                {
                    if (is_on_grain(split, entry.part))
                        continue;
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            "part [" + std::to_string(entry.part.begin) + ", " +
                                                std::to_string(entry.part.end) + ") is not cut on grain " +
                                                std::to_string(split.grain) + " of extent " +
                                                std::to_string(split.extent) + "; cut every part on the grain."});
                }
                return {};
            }

            /** @brief Returns the error of the first part of @p parts that @p runner cannot reach, or nothing. */
            [[nodiscard]] Result<void> check_reach(const PartRunner& runner, span<const SplitDispatchPart> parts)
            {
                for (const SplitDispatchPart& entry : parts)
                {
                    const Result<void> reached = runner.reaches(entry.executor);
                    if (!reached)
                        return reached;
                }
                return {};
            }

            /** @brief Returns the node's parameters as the span an order carries. */
            [[nodiscard]] span<const std::uint64_t> parameters_of(const NodeSplit& split) noexcept
            {
                return span<const std::uint64_t>(split.parameters.data(), split.parameters.size());
            }

            /** @brief Returns the part that covers the whole axis, the range the fold is called with. */
            [[nodiscard]] SplitPart whole_range_of(const NodeSplit& split) noexcept
            {
                return SplitPart{split.axis, 0, split.extent, 0, 1};
            }

            /** @brief Hands the fold of @p split over the whole axis to @p runner on @p at, after @p events. */
            [[nodiscard]] Result<sycl::event> fold_after(const NodeSplit& split, span<const sycl::event> events,
                                                         KernelPointers* pointers, PartRunner& runner,
                                                         const PartExecutor& at)
            {
                if (split.join.kind != JoinKind::Fold)
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            "a fold was asked of a split whose join is not JoinKind::Fold; state the "
                                            "fold operation in the split's join."});
                Result<PartStart> started = runner.run(
                    PartOrder{at, split.join.fold, parameters_of(split), whole_range_of(split), events, pointers});
                if (!started)
                    return make_error(std::move(started.error()));
                const sycl::event* event = started.value().event();
                if (event == nullptr)
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            "the fold of a split was handed to a runner that ends it elsewhere; run "
                                            "the fold on a device of this machine."});
                return *event;
            }
        } // namespace

        Result<sycl::event> dispatch_split(const NodeSplit& split, span<const SplitDispatchPart> parts,
                                           span<const sycl::event> dependencies, KernelPointers* pointers,
                                           PartRunner& runner, SplitStage stage, PartSubmissions* submitted,
                                           Node* node)
        {
            if (parts.empty())
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a split node was handed no part; place at least one part."});
            if (stage == SplitStage::Join)
            {
                // A fold node holds one entry, the device its fold runs on.
                const Result<void> fold_reached = runner.reaches(parts[0].executor);
                if (!fold_reached)
                    return make_error(fold_reached.error());
                return fold_after(split, dependencies, pointers, runner, parts[0].executor);
            }

            const Result<void> on_grain = check_grain(split, parts);
            if (!on_grain)
                return make_error(on_grain.error());
            const Result<void> reached = check_reach(runner, parts);
            if (!reached)
                return make_error(reached.error());

            std::vector<sycl::event> part_events;
            part_events.reserve(parts.size());
            // The join and the fold run where the first part that ended through an event ran.
            const PartExecutor* join_at = nullptr;
            bool counted_any = false;
            for (const SplitDispatchPart& entry : parts)
            {
                const std::uint64_t submit_ns =
                    submitted != nullptr && submitted->steady_now ? submitted->steady_now() : 0;
                const Result<PartStart> handed = runner.run(PartOrder{entry.executor, split.operation,
                                                                      parameters_of(split), entry.part, dependencies,
                                                                      pointers, node});
                if (!handed)
                {
                    // A failed node's buffers may be freed once it is reported, so the parts in flight end first.
                    wait_each(span<const sycl::event>(part_events.data(), part_events.size()));
                    return make_error(handed.error());
                }
                const sycl::event* event = handed.value().event();
                if (event == nullptr)
                {
                    counted_any = true;
                    continue;
                }
                if (join_at == nullptr)
                    join_at = &entry.executor;
                part_events.push_back(*event);
                if (submitted != nullptr)
                    submitted->parts.push_back(SubmittedPart{entry.executor, entry.part, *event, submit_ns});
            }

            const span<const sycl::event> after_parts(part_events.data(), part_events.size());
            const bool folds_here = stage != SplitStage::Parts && split.join.kind == JoinKind::Fold;
            if (folds_here && counted_any)
            {
                wait_each(after_parts);
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a folding split ran a part whose end the node counts, so its fold cannot "
                                        "follow in this dispatch; plan the split's coherence so a fold node runs it."});
            }
            // Every part ends through the node's count; its polled event has nothing to wait for.
            if (join_at == nullptr)
                return sycl::event();
            if (!folds_here)
                return runner.join(*join_at, after_parts);
            const Result<sycl::event> folded = fold_after(split, after_parts, pointers, runner, *join_at);
            if (!folded)
            {
                wait_each(after_parts);
                return make_error(folded.error());
            }
            return folded.value();
        }
    } // namespace Internal::Graph
} // namespace SushiRuntime
