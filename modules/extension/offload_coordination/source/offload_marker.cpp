/**************************************************************************/
/* offload_marker.cpp                                                     */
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
 * @file offload_marker.cpp
 * @brief Defines OffloadMarker and the table of reasons a node stays on the master.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/offload_marker.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/offload_handles.hpp>
#include <SushiRuntime/offload_coordination/rule_placement.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds one node as the reasons to stay look at it. */
            struct Candidate
            {
                /** @brief The node, before anything is written onto it. */
                const Internal::Graph::Node& node;

                /** @brief Names the shared buffers. */
                const SharedBuffers& buffers;

                /** @brief Tells which operations an alive worker runs. */
                const WorkerDirectory& directory;

                /** @brief Whether a rule names another machine, whose worker may come later. */
                bool may_wait = false;

                /** @brief Whether every buffer looked up so far is shared. */
                bool is_every_buffer_shared = true;

                /** @brief The handles of the shared buffers looked up so far. */
                std::unique_ptr<OffloadHandles> operands = std::make_unique<OffloadHandles>();
            };

            /** @brief Describes one reason a node stays on the master. */
            struct StayReason
            {
                /** @brief Returns whether the reason applies to a node. */
                bool (*applies)(const Candidate& candidate);

                /** @brief Names what a rule for another machine reports; none when it waits. */
                std::optional<UnreachableCause> cause;

                /** @brief Holds the words of the WARN; null for a node nobody expects to leave. */
                const char* words;
            };

            /** @brief Returns whether a node names no operation. */
            bool names_no_operation(const Candidate& candidate)
            {
                return candidate.node.metadata.op_id.value == 0;
            }

            /** @brief Returns whether the plan cut a node into parts, each placed on its own. */
            bool is_cut_into_parts(const Candidate& candidate)
            {
                return candidate.node.placed_split != nullptr;
            }

            /** @brief Returns whether no alive worker runs a node that may not wait for one. */
            bool has_no_worker(const Candidate& candidate)
            {
                return !candidate.may_wait &&
                       !candidate.directory.supports(candidate.node.metadata.op_id);
            }

            /** @brief Returns whether a buffer the node touches is not shared. */
            bool touches_an_unshared_buffer(const Candidate& candidate)
            {
                return !candidate.is_every_buffer_shared;
            }

            /**
             * @brief Returns whether two of a node's writes name one buffer.
             *
             * One dispatch raises the version of each output once, so a buffer listed twice
             * would leave with two versions and the fence would refuse one of them.
             */
            bool writes_a_buffer_twice(const Candidate& candidate)
            {
                const SushiRuntime::span<const BufferHandle> writes = candidate.operands->outputs();
                for (std::size_t later = 1; later < writes.size(); ++later)
                    for (std::size_t earlier = 0; earlier < later; ++earlier)
                        if (writes[earlier].id == writes[later].id)
                            return true;
                return false;
            }

            /**
             * @brief Returns whether a write covers only some bytes of a shared buffer.
             *
             * A worker sends whole buffers back, over the bytes such a node leaves to others.
             */
            bool writes_a_buffer_in_part(const Candidate& candidate)
            {
                const std::vector<BufferRegion>& writes = candidate.node.io_writes_;
                return std::any_of(writes.begin(), writes.end(),
                                   [&candidate](const BufferRegion& region)
                                   {
                                       const std::optional<BufferHandle> handle =
                                           candidate.buffers.lookup(region.base);
                                       return handle.has_value() &&
                                              (region.offset != 0 ||
                                               region.end() < handle->size_bytes);
                                   });
            }

            /** @brief Lists the reasons in the order they are asked; the first to apply wins. */
            constexpr std::array<StayReason, 6> K_STAY_REASONS{{
                {&names_no_operation, UnreachableCause::Untagged, nullptr},
                {&is_cut_into_parts, UnreachableCause::Split, nullptr},
                {&has_no_worker, std::nullopt, "no live worker for the op"},
                {&touches_an_unshared_buffer, UnreachableCause::NotShared, "buffer not shared"},
                {&writes_a_buffer_twice, UnreachableCause::WrittenTwice, "buffer written twice"},
                {&writes_a_buffer_in_part, UnreachableCause::WrittenInPart,
                 "buffer written in part"},
            }};

            /** @brief Counts the leading reasons that read no buffer of the node. */
            constexpr std::size_t K_REASONS_WITHOUT_BUFFERS = 3;

            /** @brief Returns the first reason of a range that applies, or null when none does. */
            const StayReason* first_reason(const StayReason* first, const StayReason* last,
                                           const Candidate& candidate)
            {
                const StayReason* const found =
                    std::find_if(first, last, [&candidate](const StayReason& reason)
                                 { return reason.applies(candidate); });
                return found == last ? nullptr : found;
            }

            /** @brief Returns whether a node names its buffers anew at each dispatch. */
            bool is_double_buffered(const Internal::Graph::Node& node) noexcept
            {
                const Internal::Graph::OffloadState* const state = node.offload_state();
                return state != nullptr && (state->live_reads || state->live_writes);
            }

            /** @brief Adds the current handle of a buffer, or notes that it is not shared. */
            void add_operand(Candidate& candidate, GlobalHandle buffer)
            {
                if (const std::optional<BufferHandle> handle = candidate.buffers.lookup(buffer))
                    candidate.operands->handles.push_back(*handle);
                else
                    candidate.is_every_buffer_shared = false;
            }

            /** @brief Adds each buffer of a double-buffered node's list; none for a null list. */
            void add_operands(Candidate& candidate,
                              const std::shared_ptr<std::vector<GlobalHandle>>& buffers)
            {
                if (buffers == nullptr)
                    return;
                for (const GlobalHandle buffer : *buffers)
                    add_operand(candidate, buffer);
            }

            /** @brief Adds the buffer of each region of a node with fixed buffers. */
            void add_operands(Candidate& candidate, const std::vector<BufferRegion>& regions)
            {
                for (const BufferRegion& region : regions)
                    add_operand(candidate, region.base);
            }

            /** @brief Looks up the buffers a node reads. */
            void look_up_reads(Candidate& candidate)
            {
                if (is_double_buffered(candidate.node))
                    add_operands(candidate, candidate.node.offload_state()->live_reads);
                else
                    add_operands(candidate, candidate.node.io_reads_);
                candidate.operands->input_count = candidate.operands->handles.size();
            }

            /** @brief Looks up the buffers a node writes. */
            void look_up_writes(Candidate& candidate)
            {
                if (is_double_buffered(candidate.node))
                    add_operands(candidate, candidate.node.offload_state()->live_writes);
                else
                    add_operands(candidate, candidate.node.io_writes_);
            }

            /** @brief Returns why a node stays, or null, and looks up its buffers on the way. */
            const StayReason* reason_to_stay(Candidate& candidate)
            {
                const StayReason* const first = K_STAY_REASONS.data();
                const StayReason* const buffered = first + K_REASONS_WITHOUT_BUFFERS;
                const StayReason* const reason = first_reason(first, buffered, candidate);
                if (reason == nullptr)
                    look_up_reads(candidate);
                look_up_writes(candidate);
                return reason != nullptr
                           ? reason
                           : first_reason(buffered, first + K_STAY_REASONS.size(), candidate);
            }

            /** @brief Counts the op-tagged nodes one mark() saw, and those that stay by reason. */
            class StayCount final
            {
                public:
                    /** @brief Counts one node; @p reason is null for a node that may leave. */
                    void add(const StayReason* reason, std::uint32_t operation) noexcept
                    {
                        if (reason != nullptr && reason->words == nullptr)
                            return;

                        ++tagged_;
                        if (reason == nullptr)
                            return;

                        if (stayed_ == 0)
                            first_operation_ = operation;
                        ++stayed_;
                        ++by_reason_[static_cast<std::size_t>(reason - K_STAY_REASONS.data())];
                    }

                    /** @brief Logs one line for all the nodes that stay, or nothing for none. */
                    void log() const
                    {
                        if (stayed_ == 0)
                            return;

                        std::string reasons;
                        for (std::size_t row = 0; row < K_STAY_REASONS.size(); ++row)
                        {
                            if (K_STAY_REASONS[row].words == nullptr)
                                continue;
                            if (!reasons.empty())
                                reasons += ", ";
                            reasons += std::to_string(by_reason_[row]);
                            reasons += ' ';
                            reasons += K_STAY_REASONS[row].words;
                        }
                        SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                                    "{} of {} op-tagged nodes will run locally: {} (first: op {})",
                                    stayed_, tagged_, reasons, first_operation_);
                    }

                private:
                    /// @brief The nodes that name an operation and are placed whole.
                    std::size_t tagged_ = 0;

                    /// @brief Of those, the nodes that stay.
                    std::size_t stayed_ = 0;

                    /// @brief The nodes that stay, by row of K_STAY_REASONS.
                    std::array<std::size_t, K_STAY_REASONS.size()> by_reason_{};

                    /// @brief The operation of the first node that stays.
                    std::uint32_t first_operation_ = 0;
            };

            /**
             * @brief Writes onto a node whether it may leave and which handles it keeps.
             *
             * A node that stays keeps only the shared buffers it writes, for LocalCompletion. A
             * double-buffered node keeps none, and a node that keeps none gets no state for it.
             */
            void store(Internal::Graph::Node& node, std::unique_ptr<OffloadHandles> operands,
                       bool is_offloadable)
            {
                if (!is_offloadable)
                {
                    const auto first = operands->handles.begin();
                    operands->handles.erase(
                        first, first + static_cast<std::ptrdiff_t>(operands->input_count));
                    operands->input_count = 0;
                }
                if (is_double_buffered(node) || (!is_offloadable && operands->handles.empty()))
                    operands.reset();

                Internal::Graph::OffloadState* const state =
                    operands != nullptr ? &node.offload() : node.offload_state();
                if (state == nullptr)
                    return;

                state->offloadable = is_offloadable;
                state->payload = std::move(operands);
                state->attempts.store(0, std::memory_order_relaxed);
            }

            /**
             * @brief Marks a node its remote rule cannot send, so the scheduler offers it and
             *        try_offload() applies the rule's absent policy.
             */
            void mark_unreachable(Internal::Graph::Node& node, UnreachableCause cause)
            {
                Internal::Graph::OffloadState& state = node.offload();
                if (state.payload == nullptr)
                    state.payload = std::make_unique<OffloadHandles>();
                static_cast<OffloadHandles*>(state.payload.get())->unreachable = cause;
                state.offloadable = true;
            }
        } // namespace

        OffloadMarker::OffloadMarker(const SharedBuffers& buffers,
                                     const WorkerDirectory& directory,
                                     RulePlacement& placement) noexcept
            : buffers_(buffers), directory_(directory), placement_(placement)
        {

        }

        void OffloadMarker::mark(SushiRuntime::span<const sushi_ptr<Internal::Graph::Node>> nodes,
                                 const std::shared_ptr<const PlacementRules>& rules)
        {
            placement_.forget_warnings();
            StayCount count;
            for (const sushi_ptr<Internal::Graph::Node>& slot : nodes)
            {
                if (slot.get() == nullptr)
                    continue;

                Internal::Graph::Node& node = *slot.get();
                const bool has_remote_rule = placement_.remote_rule(node, rules.get()) != nullptr;
                Candidate candidate{node, buffers_, directory_, has_remote_rule};
                const StayReason* const reason = reason_to_stay(candidate);
                store(node, std::move(candidate.operands), reason == nullptr);

                if (has_remote_rule && reason != nullptr && reason->cause.has_value())
                    mark_unreachable(node, *reason->cause);
                else
                    count.add(reason, node.metadata.op_id.value);

                if (Internal::Graph::OffloadState* const state = node.offload_state())
                    state->rules = rules;
            }
            count.log();
        }
    } // namespace Distributed
} // namespace SushiRuntime
