/**************************************************************************/
/* offload_dispatcher.hpp                                                 */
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
 * @file offload_dispatcher.hpp
 * @brief Declares OffloadDispatcher, which decides at dispatch where a marked node runs.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/cluster_load/placement_decision.hpp>

#include <SushiRuntime/offload_coordination/offload_handles.hpp>

namespace SushiRuntime
{
    class Clock;
    struct PlacementRule;

    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        class CurrentHandles;
        class HeldNodes;
        class NodeReturn;
        class NodeSender;
        class OffloadPolicy;
        class RulePlacement;
        class SharedBuffers;
        class WorkerDirectory;

        /**
         * @brief Holds the dispatcher's counters since it was built.
         */
        struct OffloadDispatcherStatistics
        {
            std::uint64_t offloaded = 0; /**< Nodes sent to a worker. */
            std::uint64_t declined = 0;  /**< try_offload() calls that returned false. */
        };

        /**
         * @brief Asks a node's rule or the policy where it goes, and carries the answer out.
         *
         * The answer is one of four: NodeSender sends the node, HeldNodes keeps it, NodeReturn
         * ends its run, or the pool that offered it runs it. It owns no mutex and no thread; it
         * calls the bricks one after another, each under that brick's own short lock.
         */
        class SUSHIRUNTIME_API OffloadDispatcher final
        {
            public:
                /**
                 * @brief Builds a dispatcher over bricks that outlive it.
                 * @param clock Read for the time a rule's wait is measured from; outlives it too.
                 */
                OffloadDispatcher(const SharedBuffers& buffers, WorkerDirectory& directory,
                                  OffloadPolicy& policy, RulePlacement& placement,
                                  HeldNodes& held, NodeSender& sender, NodeReturn& returned,
                                  const Clock& clock) noexcept;

                OffloadDispatcher(const OffloadDispatcher&) = delete;
                OffloadDispatcher& operator=(const OffloadDispatcher&) = delete;
                OffloadDispatcher(OffloadDispatcher&&) = delete;
                OffloadDispatcher& operator=(OffloadDispatcher&&) = delete;

                /**
                 * @brief Dispatches a ready node; the body of OffloadCoordinator::try_offload().
                 *
                 * A node that is marked unreachable, iterates a window this step set or is at the
                 * attempt cap stays, by its remote rule's absent policy if it has one. Every other
                 * node goes where its rule or the policy says, or is held for a wait.
                 * @return False when the pool must run the node, true when another owner took it.
                 */
                [[nodiscard]] bool try_offload(Internal::Graph::Node& node);

                /** @brief Returns the counters; reads atomics and takes no lock. */
                [[nodiscard]] OffloadDispatcherStatistics statistics() const noexcept;

            private:
                /** @brief Returns where a node goes: by its rule, or by the policy without one. */
                [[nodiscard]] PlacementDecision decide(const Internal::Graph::Node& node,
                                                       const PlacementRule* rule,
                                                       std::uint64_t estimated_bytes);

                /**
                 * @brief Keeps a node that cannot leave: declines it, or applies the absent policy
                 *        of its remote rule through RulePlacement::decide_unreachable().
                 * @param remote_rule Null when no rule sends the node to another machine.
                 * @return False when the pool must run the node; true when the sink owns it.
                 */
                [[nodiscard]] bool keep_here(Internal::Graph::Node& node,
                                             const PlacementRule* remote_rule,
                                             UnreachableCause cause);

                /**
                 * @brief Sends a node to the worker a decision named, or frees the slot it counted.
                 * @return False when the node did not leave and the pool must run it.
                 */
                [[nodiscard]] bool send(Internal::Graph::Node& node, const RunOnWorker& target,
                                        CurrentHandles& handles);

                /**
                 * @brief Hands a node to the held table until a decision's time.
                 * @return None when a release ran since @p releases was read: decide again.
                 */
                [[nodiscard]] std::optional<bool> hold(Internal::Graph::Node& node,
                                                       const WaitForTarget& wait,
                                                       std::uint64_t releases);

                /**
                 * @brief Ends the node's run with the error of a Fail rule, through the sink.
                 * @return True: the sink owns the node; false when no sink is bound.
                 */
                [[nodiscard]] bool refuse(Internal::Graph::Node& node, const FailRun& failure);

                /** @brief Counts one node that stays and returns false. */
                [[nodiscard]] bool decline() noexcept;

                /// @brief Names and versions of the shared buffers.
                const SharedBuffers& buffers_;

                /// @brief Shows the policy the alive workers and counts a slot on the one it names.
                WorkerDirectory& directory_;

                /// @brief Names the worker of a node no rule places.
                OffloadPolicy& policy_;

                /// @brief Places a node by its winning rule.
                RulePlacement& placement_;

                /// @brief Owns the nodes a rule holds for an absent worker.
                HeldNodes& held_;

                /// @brief Sends a node to its worker.
                NodeSender& sender_;

                /// @brief Ends a run and frees the slot of a node that did not leave.
                NodeReturn& returned_;

                /// @brief Tells when a node is offered.
                const Clock& clock_;

                /// @brief Nodes sent to a worker.
                std::atomic<std::uint64_t> offloaded_{0};

                /// @brief try_offload() calls that returned false.
                std::atomic<std::uint64_t> declined_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
