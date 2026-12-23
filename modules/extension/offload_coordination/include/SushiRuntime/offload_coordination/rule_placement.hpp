/**************************************************************************/
/* rule_placement.hpp                                                     */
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
 * @file rule_placement.hpp
 * @brief Declares RulePlacement, which places a node by the rule that won for it.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/cluster_load/placement_decision.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/placement/placement_rule.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>

#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/offload_handles.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph { struct Node; }

    namespace Distributed
    {
        class WorkerDirectory;

        /**
         * @brief Decides where a node goes from its winning rule, in place of the OffloadPolicy.
         *
         * A target device_on() finds on the master keeps the node local. Otherwise
         * pick_by_target() takes a slot on a worker the target names; an absent target follows
         * if_absent, a wait timed from the first offer, and an unreachable one at once. Its
         * lock guards the warnings it logged; the directory and held table take their own.
         */
        class SUSHIRUNTIME_API RulePlacement final
        {
            public:
                /**
                 * @brief Builds the placement over bricks that outlive it.
                 * @param master The facts of the machine the master runs on; copied.
                 */
                RulePlacement(WorkerDirectory& directory, HeldNodes& held, NodeFacts master);

                RulePlacement(const RulePlacement&) = delete;
                RulePlacement& operator=(const RulePlacement&) = delete;
                RulePlacement(RulePlacement&&) = delete;
                RulePlacement& operator=(RulePlacement&&) = delete;

                /**
                 * @brief Returns whether a rule's target names the master: its machine part
                 *        matches and its device part picks a device there.
                 */
                [[nodiscard]] bool names_master(const PlacementRule& rule) const noexcept;

                /** @brief Returns the rule of @p rules that won for a node, or null for none. */
                [[nodiscard]] static const PlacementRule*
                winning_rule(const Internal::Graph::Node& node,
                             const PlacementRules* rules) noexcept;

                /** @brief Returns the winning rule when it names another machine, else null. */
                [[nodiscard]] const PlacementRule*
                remote_rule(const Internal::Graph::Node& node,
                            const PlacementRules* rules) const noexcept;

                /**
                 * @brief Returns where a node goes under its winning rule.
                 *
                 * A worker that matches but has no room holds the node with no end, until a
                 * slot frees. On RunOnWorker a slot of that worker is taken.
                 * @param position The rule's position in its set, for the error of Fail.
                 */
                [[nodiscard]] PlacementDecision decide(const PlacementRule& rule,
                                                       std::size_t position,
                                                       const Internal::Graph::Node& node,
                                                       std::chrono::steady_clock::time_point now);

                /**
                 * @brief Returns where a node goes when its rule names another machine but the
                 *        node cannot get there.
                 *
                 * Fail ends the run; Local and Wait run it on the master at once, since waiting
                 * cannot remove the cause. A fallback logs one WARN per rule and cause.
                 * @param position The rule's position in its set, for the error and the log.
                 */
                [[nodiscard]] PlacementDecision decide_unreachable(
                    const PlacementRule& rule, std::size_t position,
                    const Internal::Graph::Node& node, UnreachableCause cause);

                /** @brief Lets each rule and cause log its fallback WARN once more. */
                void forget_warnings();

            private:
                /** @brief Returns whether a rule and cause have not logged their WARN yet. */
                [[nodiscard]] bool is_first_warning(const PlacementRule& rule,
                                                    UnreachableCause cause);

                /** @brief Applies if_absent to a node whose target no alive worker matches. */
                [[nodiscard]] PlacementDecision follow_if_absent(
                    const PlacementRule& rule, std::size_t position,
                    const Internal::Graph::Node& node, std::chrono::steady_clock::time_point now);

                /// @brief Shows the alive workers and counts a slot on the one picked.
                WorkerDirectory& directory_;

                /// @brief Keeps the first offer of each waiting node.
                HeldNodes& held_;

                /// @brief The master's own facts, for a rule that names this machine.
                NodeFacts master_;

                /// @brief Guards warned_.
                std::mutex warned_mutex_;

                /// @brief Lists each rule and cause whose fallback WARN was logged.
                std::vector<std::pair<const PlacementRule*, UnreachableCause>> warned_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
