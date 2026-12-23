/**************************************************************************/
/* rule_placement.cpp                                                     */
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
 * @file rule_placement.cpp
 * @brief Implements RulePlacement: the master, a named worker, or the rule's if_absent.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/rule_placement.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <utility>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/placement/placement_target_matching.hpp>
#include <SushiRuntime/task/node.hpp>

#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/target_pick.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the error of a Fail rule whose target is absent. */
            [[nodiscard]] Error absent_target_error(const PlacementRule& rule,
                                                    std::size_t position,
                                                    const Internal::Graph::Node& node)
            {
                const char* name = node.metadata.name != nullptr ? node.metadata.name : "";
                return Error{ErrorCode::InvalidState,
                             "placement rule " + describe_rule(rule, position) +
                                 " places node \"" + name + "\" on " +
                                 describe_target(rule.target) +
                                 ", which no alive worker with the node's kernel matches, and "
                                 "the rule's if_absent is Fail. Start that worker, or set "
                                 "if_absent to Local or Wait."};
            }

            /** @brief Returns the clause that says why a node cannot reach its target. */
            [[nodiscard]] const char* describe_cause(UnreachableCause cause) noexcept
            {
                switch (cause)
                {
                    case UnreachableCause::Untagged:
                        return "it names no operation, so no worker can run it";
                    case UnreachableCause::NotShared:
                        return "a buffer it touches is not shared";
                    case UnreachableCause::WrittenTwice:
                        return "two of its writes name one shared buffer";
                    case UnreachableCause::WrittenInPart:
                        return "it writes only some bytes of a shared buffer, and a worker sends "
                               "whole buffers back";
                    case UnreachableCause::LateWindow:
                        return "this step set it a window of its own, which a dispatch does not "
                               "carry";
                    case UnreachableCause::Split:
                        return "the plan cut it into parts, which are placed one by one";
                    case UnreachableCause::OutOfAttempts:
                        break;
                }
                return "it used every dispatch to a worker it may have in this run";
            }

            /** @brief Returns the error of a Fail rule whose node cannot reach its target. */
            [[nodiscard]] Error unreachable_error(const PlacementRule& rule, std::size_t position,
                                                  const Internal::Graph::Node& node,
                                                  UnreachableCause cause)
            {
                const char* name = node.metadata.name != nullptr ? node.metadata.name : "";
                const ErrorCode code = cause == UnreachableCause::OutOfAttempts
                                           ? ErrorCode::InvalidState
                                           : ErrorCode::InvalidArgument;
                return Error{code, "placement rule " + describe_rule(rule, position) +
                                       " places node \"" + name + "\" on " +
                                       describe_target(rule.target) +
                                       ", which the node cannot reach: " + describe_cause(cause) +
                                       "; the rule's if_absent is Fail. Let the node travel, or "
                                       "set if_absent to Local or Wait."};
            }

            /** @brief Returns start plus bound, or the latest time point when the sum overflows. */
            [[nodiscard]] std::chrono::steady_clock::time_point
            saturating_end(std::chrono::steady_clock::time_point start,
                           std::chrono::milliseconds bound) noexcept
            {
                using Clock = std::chrono::steady_clock;
                // Compared in milliseconds: a huge bound in the clock's finer unit overflows.
                const std::chrono::milliseconds room =
                    std::chrono::duration_cast<std::chrono::milliseconds>(
                        Clock::time_point::max() - start);
                if (bound >= room)
                    return Clock::time_point::max();
                return start + std::chrono::duration_cast<Clock::duration>(bound);
            }
        } // namespace

        RulePlacement::RulePlacement(WorkerDirectory& directory, HeldNodes& held,
                                     NodeFacts master)
            : directory_(directory), held_(held), master_(std::move(master))
        {

        }

        bool RulePlacement::names_master(const PlacementRule& rule) const noexcept
        {
            return device_on(rule.target, master_).has_value();
        }

        const PlacementRule* RulePlacement::winning_rule(const Internal::Graph::Node& node,
                                                         const PlacementRules* rules) noexcept
        {
            const std::optional<std::uint32_t> position = node.metadata.placement_rule;
            if (rules == nullptr || !position.has_value() || *position >= rules->size())
                return nullptr;
            return &rules->rule(*position);
        }

        const PlacementRule* RulePlacement::remote_rule(const Internal::Graph::Node& node,
                                                        const PlacementRules* rules) const noexcept
        {
            const PlacementRule* const rule = winning_rule(node, rules);
            return rule != nullptr && !names_master(*rule) ? rule : nullptr;
        }

        PlacementDecision RulePlacement::decide(const PlacementRule& rule, std::size_t position,
                                                const Internal::Graph::Node& node,
                                                std::chrono::steady_clock::time_point now)
        {
            if (names_master(rule))
                return RunLocally{};

            const TargetPick pick =
                pick_by_target(directory_, rule.target, node.metadata.op_id);
            if (pick.status == TargetStatus::Picked)
                return RunOnWorker{static_cast<int>(pick.worker.value), pick.device_index,
                                   rule.deadline};

            // A busy target is present: the node waits for its slot, whatever if_absent says.
            if (pick.status == TargetStatus::Busy)
                return WaitForTarget{std::chrono::steady_clock::time_point::max()};
            return follow_if_absent(rule, position, node, now);
        }

        PlacementDecision RulePlacement::decide_unreachable(const PlacementRule& rule,
                                                            std::size_t position,
                                                            const Internal::Graph::Node& node,
                                                            UnreachableCause cause)
        {
            if (rule.if_absent.action == AbsentAction::Fail)
                return FailRun{unreachable_error(rule, position, node, cause)};

            if (is_first_warning(rule, cause))
            {
                const char* name = node.metadata.name != nullptr ? node.metadata.name : "";
                SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "placement rule {} places node \"{}\" on {}, which it cannot reach: "
                            "{}; it runs on the master, as does every node this rule strands "
                            "for that reason",
                            describe_rule(rule, position), name, describe_target(rule.target),
                            describe_cause(cause));
            }
            return RunLocally{};
        }

        void RulePlacement::forget_warnings()
        {
            const std::lock_guard<std::mutex> lock(warned_mutex_);
            warned_.clear();
        }

        bool RulePlacement::is_first_warning(const PlacementRule& rule, UnreachableCause cause)
        {
            const std::pair<const PlacementRule*, UnreachableCause> key{&rule, cause};
            const std::lock_guard<std::mutex> lock(warned_mutex_);
            if (std::find(warned_.begin(), warned_.end(), key) != warned_.end())
                return false;
            warned_.push_back(key);
            return true;
        }

        PlacementDecision RulePlacement::follow_if_absent(const PlacementRule& rule,
                                                          std::size_t position,
                                                          const Internal::Graph::Node& node,
                                                          std::chrono::steady_clock::time_point now)
        {
            switch (rule.if_absent.action)
            {
                case AbsentAction::Local:
                    return RunLocally{};
                case AbsentAction::Wait:
                {
                    const std::chrono::steady_clock::time_point until =
                        saturating_end(held_.first_offer(node, now), rule.if_absent.bound);
                    if (now < until)
                        return WaitForTarget{until};
                    return RunLocally{};
                }
                case AbsentAction::Fail:
                    break;
            }
            return FailRun{absent_target_error(rule, position, node)};
        }

    } // namespace Distributed
} // namespace SushiRuntime
