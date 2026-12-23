/**************************************************************************/
/* offload_dispatcher.cpp                                                 */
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
 * @file offload_dispatcher.cpp
 * @brief Defines OffloadDispatcher.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/offload_dispatcher.hpp>

#include <type_traits>
#include <variant>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/offload_coordination/current_handles.hpp>
#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/node_sender.hpp>
#include <SushiRuntime/offload_coordination/offload_attempts.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/policy_pick.hpp>
#include <SushiRuntime/offload_coordination/rule_placement.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Returns whether this step has the node iterate a window of its own.
             *
             * A dispatch carries the parameters of the node and no window, so a worker would
             * compute the whole width.
             */
            bool has_window_of_its_own(const Internal::Graph::Node& node) noexcept
            {
                const Internal::Graph::LateBindings* const controls = node.bindings_.get();
                if (controls == nullptr)
                    return false;
                return controls->device_count != nullptr || controls->device_base != nullptr ||
                       controls->base.load(std::memory_order_relaxed) != 0 ||
                       controls->count.load(std::memory_order_relaxed) < node.baked_width;
            }

            /** @brief Returns the cause OffloadMarker marked a node with; none when it did not. */
            std::optional<UnreachableCause>
            marked_cause(const Internal::Graph::OffloadState& state) noexcept
            {
                const auto* const kept = static_cast<const OffloadHandles*>(state.payload.get());
                return kept != nullptr ? kept->unreachable : std::nullopt;
            }
        } // namespace

        OffloadDispatcher::OffloadDispatcher(const SharedBuffers& buffers,
                                             WorkerDirectory& directory, OffloadPolicy& policy,
                                             RulePlacement& placement, HeldNodes& held,
                                             NodeSender& sender, NodeReturn& returned,
                                             const Clock& clock) noexcept
            : buffers_(buffers),
              directory_(directory),
              policy_(policy),
              placement_(placement),
              held_(held),
              sender_(sender),
              returned_(returned),
              clock_(clock)
        {

        }

        bool OffloadDispatcher::try_offload(Internal::Graph::Node& node)
        {
            const Internal::Graph::OffloadState* const state = node.offload_state();
            if (state == nullptr)
                return decline();

            // A late-bound node disabled for the step completes at once in the pool.
            if (node.bindings_ && !node.bindings_->enabled.load(std::memory_order_relaxed))
                return decline();

            const PlacementRule* const remote_rule =
                placement_.remote_rule(node, state->rules.get());
            if (remote_rule != nullptr)
                if (const std::optional<UnreachableCause> cause = marked_cause(*state))
                    return keep_here(node, remote_rule, *cause);

            if (has_window_of_its_own(node))
                return keep_here(node, remote_rule, UnreachableCause::LateWindow);

            if (state->attempts.load(std::memory_order_relaxed) >= K_MAXIMUM_OFFLOAD_ATTEMPTS)
                return keep_here(node, remote_rule, UnreachableCause::OutOfAttempts);

            thread_local CurrentHandles handles;
            if (!handles.read(buffers_, *state))
                return keep_here(node, remote_rule, UnreachableCause::NotShared);

            // A release between the decision and the hold would be missed; decide again then.
            const PlacementRule* const rule =
                RulePlacement::winning_rule(node, state->rules.get());
            for (;;)
            {
                const std::uint64_t releases = held_.releases();
                const PlacementDecision decision = decide(node, rule, handles.input_bytes());
                const std::optional<bool> taken = std::visit(
                    [&](const auto& outcome) -> std::optional<bool>
                    {
                        using Outcome = std::decay_t<decltype(outcome)>;
                        if constexpr (std::is_same_v<Outcome, RunOnWorker>)
                            return send(node, outcome, handles);
                        else if constexpr (std::is_same_v<Outcome, WaitForTarget>)
                            return hold(node, outcome, releases);
                        else if constexpr (std::is_same_v<Outcome, FailRun>)
                            return refuse(node, outcome);
                        else
                        {
                            static_assert(std::is_same_v<Outcome, RunLocally>,
                                          "each outcome a decision may name is carried out here");
                            return decline();
                        }
                    },
                    decision);
                if (taken.has_value())
                    return *taken;
            }
        }

        PlacementDecision OffloadDispatcher::decide(const Internal::Graph::Node& node,
                                                    const PlacementRule* rule,
                                                    std::uint64_t estimated_bytes)
        {
            if (rule == nullptr)
            {
                const std::optional<PeerID> worker =
                    pick_by_policy(directory_, policy_, node, estimated_bytes);
                if (!worker.has_value())
                    return RunLocally{};
                return RunOnWorker{static_cast<int>(worker->value), 0, std::nullopt};
            }

            const PlacementDecision decision = placement_.decide(
                *rule, *node.metadata.placement_rule, node, steady_time(clock_));
            if (!std::holds_alternative<WaitForTarget>(decision))
                held_.forget(node);
            return decision;
        }

        bool OffloadDispatcher::keep_here(Internal::Graph::Node& node,
                                          const PlacementRule* remote_rule,
                                          UnreachableCause cause)
        {
            if (remote_rule == nullptr)
                return decline();

            held_.forget(node);
            const PlacementDecision decision = placement_.decide_unreachable(
                *remote_rule, *node.metadata.placement_rule, node, cause);
            if (const FailRun* const failure = std::get_if<FailRun>(&decision))
                return refuse(node, *failure);
            return decline();
        }

        bool OffloadDispatcher::send(Internal::Graph::Node& node, const RunOnWorker& target,
                                     CurrentHandles& handles)
        {
            if (!sender_.send(node, target, handles))
            {
                returned_.return_slot(PeerID{static_cast<std::uint32_t>(target.worker_id)});
                return decline();
            }

            offloaded_.fetch_add(1, std::memory_order_relaxed);
            return true;
        }

        std::optional<bool> OffloadDispatcher::hold(Internal::Graph::Node& node,
                                                    const WaitForTarget& wait,
                                                    std::uint64_t releases)
        {
            const HoldStatus status = held_.hold(node, wait.until, releases);
            if (status == HoldStatus::Held)
                return true;
            if (status == HoldStatus::Stale)
                return std::nullopt;

            held_.forget(node);
            return decline();
        }

        bool OffloadDispatcher::refuse(Internal::Graph::Node& node, const FailRun& failure)
        {
            if (!returned_.is_bound())
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "{} No sink is bound, so the node runs on the master.",
                             failure.error.message);
                return decline();
            }

            returned_.fail(node, failure.error);
            return true;
        }

        OffloadDispatcherStatistics OffloadDispatcher::statistics() const noexcept
        {
            OffloadDispatcherStatistics snapshot;
            snapshot.offloaded = offloaded_.load(std::memory_order_relaxed);
            snapshot.declined = declined_.load(std::memory_order_relaxed);
            return snapshot;
        }

        bool OffloadDispatcher::decline() noexcept
        {
            declined_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    } // namespace Distributed
} // namespace SushiRuntime
