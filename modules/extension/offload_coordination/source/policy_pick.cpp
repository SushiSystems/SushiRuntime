/**************************************************************************/
/* policy_pick.cpp                                                        */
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
 * @file policy_pick.cpp
 * @brief Implements the pick of a worker by the cluster's policy.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/policy_pick.hpp>

#include <cstddef>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/task/node.hpp>

#include <SushiRuntime/offload_coordination/task_description.hpp>
#include <SushiRuntime/offload_coordination/worker_chooser.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Asks a policy among the workers that can take one node. */
            class PolicyChooser final : public WorkerChooser
            {
                public:
                    /** @brief Builds the chooser of one pick; all three outlive it. */
                    PolicyChooser(OffloadPolicy& policy, const Internal::Graph::Node& node,
                                  std::uint64_t estimated_bytes) noexcept
                        : policy_(policy), node_(node), estimated_bytes_(estimated_bytes)
                    {

                    }

                    /** @brief Returns the worker the policy names among those it is shown. */
                    [[nodiscard]] std::optional<std::size_t>
                    choose(SushiRuntime::span<const WorkerOffer> offers) override
                    {
                        thread_local std::vector<WorkerLoad> candidates;
                        candidates.clear();
                        for (const WorkerOffer& offer : offers)
                        {
                            if (can_take(offer))
                                candidates.push_back(offer.load);
                        }
                        if (candidates.empty())
                            return std::nullopt;

                        const std::optional<int> choice = policy_.pick_worker(
                            describe_task(node_.metadata),
                            SushiRuntime::span<const WorkerLoad>(candidates.data(),
                                                                 candidates.size()),
                            estimated_bytes_);
                        if (!choice.has_value())
                            return std::nullopt;

                        // A policy may name a worker it was not shown; such a pick counts as none.
                        for (std::size_t index = 0; index < offers.size(); ++index)
                        {
                            if (offers[index].load.worker_id == *choice && can_take(offers[index]))
                                return index;
                        }
                        return std::nullopt;
                    }

                private:
                    /** @brief Returns whether a worker has room and the node's kernel. */
                    [[nodiscard]] bool can_take(const WorkerOffer& offer) const noexcept
                    {
                        return offer.has_room() && offer.runs(node_.metadata.op_id);
                    }

                    /// @brief Names the worker.
                    OffloadPolicy& policy_;

                    /// @brief The node that looks for a worker.
                    const Internal::Graph::Node& node_;

                    /// @brief Bytes of the node's inputs.
                    std::uint64_t estimated_bytes_;
            };
        } // namespace

        std::optional<PeerID> pick_by_policy(WorkerDirectory& directory, OffloadPolicy& policy,
                                             const Internal::Graph::Node& node,
                                             std::uint64_t estimated_bytes)
        {
            PolicyChooser chooser(policy, node, estimated_bytes);
            return directory.take_slot(chooser);
        }
    } // namespace Distributed
} // namespace SushiRuntime
