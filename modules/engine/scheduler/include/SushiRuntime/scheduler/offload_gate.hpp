/**************************************************************************/
/* offload_gate.hpp                                                       */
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
 * @file offload_gate.hpp
 * @brief Declares OffloadGate, which offers a dispatched node to the offload coordinator.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <memory>

#include <SushiRuntime/scheduler/run_outcome.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_coordinator.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/task.hpp>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Offers each offloadable node a worker dispatches to the installed coordinator
         *        and counts the offers it took.
         * @see modules/engine/scheduler/README.md
         */
        class OffloadGate final
        {
            public:
                /**
                 * @brief Installs the coordinator nodes are offered to.
                 * @pre The pool runs no node.
                 * @param coordinator Not owned; null removes the installed one.
                 */
                void install(Internal::Graph::OffloadCoordinator* coordinator) noexcept
                {
                    coordinator_ = coordinator;
                }

                /**
                 * @brief Lets the coordinator mark the nodes of a compiled graph it may take.
                 * @pre None of the nodes has been submitted.
                 * @param nodes Borrowed for the call; with no coordinator nothing happens.
                 * @param rules Passed on to the coordinator as given.
                 */
                void prepare(span<const sushi_ptr<Internal::Graph::Node>> nodes,
                             const std::shared_ptr<const PlacementRules>& rules) const
                {
                    if (coordinator_ != nullptr)
                        coordinator_->prepare(nodes, rules);
                }

                /**
                 * @brief Offers @p task to the coordinator.
                 * @param outcome A node of an aborting run is not offered; it stays local.
                 * @return True when the coordinator took the node and now owns it.
                 */
                [[nodiscard]] bool offer(Task& task, const RunOutcome& outcome)
                {
                    if (coordinator_ == nullptr || !task.is_graph_node())
                        return false;

                    Internal::Graph::Node& node = static_cast<Internal::Graph::Node&>(task);
                    Internal::Graph::OffloadState* state = node.offload_state();
                    if (state == nullptr || !state->offloadable)
                        return false;

                    if (outcome.is_aborting())
                    {
                        // No coordinator hears of a skipped node, so its count starts over here.
                        state->attempts.store(0, std::memory_order_relaxed);
                        return false;
                    }

                    // A split node queued to run a part a worker gave back runs that part here.
                    if (node.split_progress.has_reruns())
                        return false;

                    if (!coordinator_->try_offload(node))
                        return false;

                    accepted_.fetch_add(1, std::memory_order_relaxed);
                    return true;
                }

                /**
                 * @brief Returns how many offers a coordinator has taken since the gate was built.
                 * @return A lifetime total; any thread may read it.
                 */
                [[nodiscard]] std::uint64_t accepted_count() const noexcept
                {
                    return accepted_.load(std::memory_order_relaxed);
                }

            private:
                /// @brief Coordinator nodes are offered to; null when none is installed.
                Internal::Graph::OffloadCoordinator* coordinator_ = nullptr;

                /// @brief Offers a coordinator took; written only on an accepted offer.
                std::atomic<std::uint64_t> accepted_{0};
        };

    } // namespace Scheduler
} // namespace SushiRuntime
