/**************************************************************************/
/* test_policy_pick.cpp                                                   */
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
 * @file test_policy_pick.cpp
 * @brief Tests which workers pick_by_policy() shows the policy and what it makes of the answer.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/policy_pick.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include "support/registered_worker.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the first worker of a test. */
    constexpr PeerID K_FIRST{1};

    /** @brief Names the second worker of a test. */
    constexpr PeerID K_SECOND{2};

    /** @brief Names the operation of the node of every test. */
    constexpr OperationID K_OPERATION{202};

    /** @brief Names an operation the node does not have. */
    constexpr OperationID K_OTHER_OPERATION{101};

    /** @brief Holds the input size every test offers a node with. */
    constexpr std::uint64_t K_INPUT_BYTES = 1024;

    /** @brief Answers with a set id and keeps what it was shown. */
    class ScriptedPolicy final : public OffloadPolicy
    {
        public:
            /** @brief Records the call and returns the set answer. */
            std::optional<int> pick_worker(const NodeOptions& task, span<const WorkerLoad> workers,
                                           std::uint64_t est_bytes) override
            {
                ++calls;
                operation = task.operation;
                estimated_bytes = est_bytes;
                shown.clear();
                for (const WorkerLoad& worker : workers)
                    shown.push_back(worker.worker_id);
                return answer;
            }

            /// @brief The id pick_worker() returns.
            std::optional<int> answer;

            /// @brief Counts the calls.
            int calls = 0;

            /// @brief The operation of the last call's task.
            OperationID operation;

            /// @brief The byte estimate of the last call.
            std::uint64_t estimated_bytes = 0;

            /// @brief The ids of the workers of the last call.
            std::vector<int> shown;
    };

    /** @brief Picks a worker for one node of K_OPERATION. */
    class Small_PolicyPick : public ::testing::Test
    {
        protected:
            /** @brief Tags the node. */
            void SetUp() override
            {
                node_->metadata.op_id = K_OPERATION;
            }

            /** @brief Registers a worker with one kernel and @p max_jobs slots. */
            void add_worker(PeerID peer, OperationID operation, std::uint32_t max_jobs)
            {
                Wire::WorkerRegistration registration;
                registration.operations = {operation};
                registration.max_jobs = max_jobs;
                TestSupport::register_worker(directory_, peer, std::move(registration),
                                             std::chrono::steady_clock::time_point());
            }

            /** @brief Picks a worker for the node. */
            std::optional<PeerID> pick()
            {
                return pick_by_policy(directory_, policy_, *node_, K_INPUT_BYTES);
            }

            /// @brief The workers.
            WorkerDirectory directory_;

            /// @brief The policy asked.
            ScriptedPolicy policy_;

            /// @brief The node that looks for a worker.
            sushi_ptr<Internal::Graph::Node> node_ = make_sushi<Internal::Graph::Node>();
    };

    /** @brief Tests that the worker the policy names is returned and one slot of it is taken. */
    TEST_F(Small_PolicyPick, TheNamedWorkerTakesTheNode)
    {
        add_worker(K_FIRST, K_OPERATION, 4);
        add_worker(K_SECOND, K_OPERATION, 1);
        policy_.answer = 2;

        const std::optional<PeerID> picked = pick();

        ASSERT_TRUE(picked.has_value());
        EXPECT_EQ(picked->value, K_SECOND.value);
        EXPECT_EQ(policy_.shown, (std::vector<int>{1, 2}));
        EXPECT_FALSE(pick().has_value()) << "the one slot of the second worker is taken";
        EXPECT_EQ(policy_.shown, std::vector<int>{1});
    }

    /** @brief Tests that the policy is told the node's operation and the bytes of its inputs. */
    TEST_F(Small_PolicyPick, ThePolicyIsToldTheOperationAndTheBytes)
    {
        add_worker(K_FIRST, K_OPERATION, 4);

        static_cast<void>(pick());

        EXPECT_EQ(policy_.operation.value, K_OPERATION.value);
        EXPECT_EQ(policy_.estimated_bytes, K_INPUT_BYTES);
    }

    /** @brief Tests that a worker without the node's kernel is not shown. */
    TEST_F(Small_PolicyPick, AWorkerWithoutTheKernelIsNotShown)
    {
        add_worker(K_FIRST, K_OTHER_OPERATION, 4);
        add_worker(K_SECOND, K_OPERATION, 4);

        static_cast<void>(pick());

        EXPECT_EQ(policy_.shown, std::vector<int>{2});
    }

    /** @brief Tests that the policy is not asked when no worker can take the node. */
    TEST_F(Small_PolicyPick, ThePolicyIsNotAskedWhenNoWorkerCanTakeTheNode)
    {
        add_worker(K_FIRST, K_OTHER_OPERATION, 4);
        add_worker(K_SECOND, K_OPERATION, 0);

        EXPECT_FALSE(pick().has_value());
        EXPECT_EQ(policy_.calls, 0);
    }

    /** @brief Tests that no worker is shown a node that names no operation. */
    TEST_F(Small_PolicyPick, ANodeWithNoOperationIsShownToNobody)
    {
        add_worker(K_FIRST, K_OPERATION, 4);
        node_->metadata.op_id = OperationID{};

        EXPECT_FALSE(pick().has_value());
        EXPECT_EQ(policy_.calls, 0);
    }

    /** @brief Tests that a policy that names nobody takes no slot. */
    TEST_F(Small_PolicyPick, APolicyThatNamesNobodyTakesNoSlot)
    {
        add_worker(K_FIRST, K_OPERATION, 1);
        ASSERT_FALSE(pick().has_value());

        policy_.answer = 1;

        EXPECT_TRUE(pick().has_value()) << "the one slot is still free";
    }

    /** @brief Tests that a worker the policy was not shown is not picked when it names it. */
    TEST_F(Small_PolicyPick, AWorkerThePolicyWasNotShownIsNotPicked)
    {
        add_worker(K_FIRST, K_OPERATION, 4);
        add_worker(K_SECOND, K_OTHER_OPERATION, 4);

        policy_.answer = 2;
        EXPECT_FALSE(pick().has_value()) << "worker 2 has no kernel for the node";
        policy_.answer = 7;
        EXPECT_FALSE(pick().has_value()) << "no worker 7 exists";
        policy_.answer = -1;
        EXPECT_FALSE(pick().has_value());
    }
} // namespace
