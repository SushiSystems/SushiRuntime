/**************************************************************************/
/* test_node_return.cpp                                                   */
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
 * @file test_node_return.cpp
 * @brief Tests NodeReturn: what each way back to the scheduler does before the node runs again.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/refusing_offload_sink.hpp>

#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/policy_pick.hpp>

#include "offload_rig.hpp"
#include "recording_part_end.hpp"

namespace OffloadTests
{
    using Internal::Graph::RefusingOffloadSink;
    using std::chrono::milliseconds;

    namespace
    {
        /** @brief Holds the end of a wait that has none. */
        constexpr std::chrono::steady_clock::time_point K_NO_END =
            std::chrono::steady_clock::time_point::max();

        /** @brief Returns a fixed point of the steady clock plus @p offset. */
        std::chrono::steady_clock::time_point at(milliseconds offset)
        {
            return std::chrono::steady_clock::time_point(std::chrono::hours(1)) + offset;
        }
    } // namespace

    /** @brief Hands tasks and nodes back over a directory with one worker. */
    class Small_NodeReturn : public OffloadRig
    {
        protected:
            /** @brief Returns the task of @p node, counted on the worker, as a removal does. */
            PendingTask task_out(Node& node)
            {
                EXPECT_TRUE(pick_by_policy(directory_, *policy_, node, 0).has_value());
                PendingTask task;
                task.task_id = pending_.allocate_task_id();
                task.node = &node;
                task.worker = worker_peer_;
                task.outputs = {*buffers_.lookup(handles_.place(second_.data()))};
                return task;
            }

            /** @brief Holds a node that waits for a slot, with no end to the wait. */
            void hold(Node& node)
            {
                ASSERT_EQ(held_.hold(node, K_NO_END, held_.releases()), HoldStatus::Held);
            }

            /// @brief A node a worker has a kernel for.
            sushi_ptr<Node> node_ =
                fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
    };

    /** @brief Tests that nothing is touched while there is nobody to give a node to. */
    TEST_F(Small_NodeReturn, BeforeASinkIsBoundNoTaskAndNoNodeIsTouched)
    {
        PendingTask task = task_out(*node_);
        hold(*node_);

        EXPECT_FALSE(returned_.is_bound());
        EXPECT_EQ(returned_.resubmit(span<PendingTask>(&task, 1)), 0u);
        returned_.offer_held();

        EXPECT_EQ(worker_inflight(), 1u);
        EXPECT_EQ(held_.size(), 1u);
        EXPECT_EQ(returned_.resubmitted(), 0u);
    }

    /** @brief Tests that a whole task frees its slot and raises its outputs before its next run. */
    TEST_F(Small_NodeReturn, AWholeTaskGoesBackWithItsOutputsRaisedAndItsSlotFree)
    {
        returned_.bind(sink_);
        PendingTask task = task_out(*node_);
        const std::uint32_t version = version_of(second_.data());

        EXPECT_EQ(returned_.resubmit(span<PendingTask>(&task, 1)), 1u);

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{node_.get()});
        EXPECT_EQ(version_of(second_.data()), version + 1);
        EXPECT_EQ(worker_inflight(), 0u);
        EXPECT_EQ(returned_.resubmitted(), 1u);
    }

    /** @brief Tests that a part goes to its end and keeps the version its neighbours write. */
    TEST_F(Small_NodeReturn, APartGoesToItsEndAndRaisesNothing)
    {
        returned_.bind(sink_);
        RecordingPartEnd end;
        PendingTask task = task_out(*node_);
        task.part = PartReturn{&end, 3};
        const std::uint32_t version = version_of(second_.data());

        EXPECT_EQ(returned_.resubmit(span<PendingTask>(&task, 1)), 1u);

        EXPECT_EQ(end.reruns, std::vector<std::size_t>{3});
        EXPECT_TRUE(sink_.resubmitted().empty());
        EXPECT_EQ(version_of(second_.data()), version);
        EXPECT_EQ(worker_inflight(), 0u);
    }

    /** @brief Tests that the slot a task gave up is offered to the node that waits for it. */
    TEST_F(Small_NodeReturn, AResubmittedTaskOffersTheHeldNodesAgain)
    {
        returned_.bind(sink_);
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        hold(*waiting);
        PendingTask task = task_out(*node_);

        returned_.resubmit(span<PendingTask>(&task, 1));

        EXPECT_EQ(sink_.resubmitted(), (std::vector<Node*>{node_.get(), waiting.get()}));
        EXPECT_EQ(held_.size(), 0u);
    }

    /** @brief Tests that a slot nothing left through is freed and offered to a held node. */
    TEST_F(Small_NodeReturn, AReturnedSlotIsFreeAndOffersTheHeldNodesAgain)
    {
        returned_.bind(sink_);
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        hold(*waiting);
        ASSERT_TRUE(pick_by_policy(directory_, *policy_, *node_, 0).has_value());

        returned_.return_slot(worker_peer_);

        EXPECT_EQ(worker_inflight(), 0u);
        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{waiting.get()});
    }

    /** @brief Tests that every held node goes back in order and a decision made before is stale. */
    TEST_F(Small_NodeReturn, EveryHeldNodeIsOfferedAgainInTheOrderItWasHeld)
    {
        returned_.bind(sink_);
        const sushi_ptr<Node> first = make_sushi<Node>();
        const sushi_ptr<Node> second = make_sushi<Node>();
        const std::uint64_t seen = held_.releases();
        ASSERT_EQ(held_.hold(*first, K_NO_END, seen), HoldStatus::Held);
        ASSERT_EQ(held_.hold(*second, K_NO_END, seen), HoldStatus::Held);

        returned_.offer_held();

        EXPECT_EQ(sink_.resubmitted(), (std::vector<Node*>{first.get(), second.get()}));
        EXPECT_EQ(held_.hold(*first, K_NO_END, seen), HoldStatus::Stale);
    }

    /** @brief Tests that a node the sink refuses is released and forgets its first offer. */
    TEST_F(Small_NodeReturn, Regression_ARefusedReofferForgetsTheFirstOffer)
    {
        RefusingOffloadSink refusing;
        returned_.bind(refusing);
        const sushi_ptr<Node> node = make_sushi<Node>();
        // The scheduling reference offer() releases; the test's own keeps the address.
        node->add_ref();
        ASSERT_EQ(node->ref_count(), 2);
        ASSERT_EQ(held_.first_offer(*node, at(milliseconds(0))), at(milliseconds(0)));

        EXPECT_EQ(returned_.offer(std::vector<Node*>{node.get()}), 1u);
        EXPECT_EQ(refusing.refusals(), 1) << "the node was offered to the sink once";

        EXPECT_EQ(node->ref_count(), 1) << "the refused node's scheduling reference was released";
        EXPECT_EQ(held_.first_offer(*node, at(milliseconds(50))), at(milliseconds(50)))
            << "the released node kept the first offer of its earlier wait";
    }

    /** @brief Tests that a node a worker finished starts its next run with no dispatch counted. */
    TEST_F(Small_NodeReturn, ACompletedNodeReachesTheSinkWithNoAttemptLeft)
    {
        returned_.bind(sink_);
        node_->offload().attempts.store(1);

        returned_.complete(*node_);

        EXPECT_EQ(sink_.completed_remote(), std::vector<Node*>{node_.get()});
        EXPECT_EQ(node_->offload_state()->attempts.load(), 0u);
    }

    /** @brief Tests that a run that ends with an error hands the sink that error. */
    TEST_F(Small_NodeReturn, AFailedNodeReachesTheSinkWithItsErrorAndNoAttemptLeft)
    {
        returned_.bind(sink_);
        node_->offload().attempts.store(1);

        returned_.fail(*node_, Error{ErrorCode::DeviceLost, "the device is gone"});

        ASSERT_EQ(sink_.failures().size(), 1u);
        EXPECT_EQ(sink_.failures()[0].first, node_.get());
        EXPECT_EQ(sink_.failures()[0].second.code, ErrorCode::DeviceLost);
        EXPECT_EQ(node_->offload_state()->attempts.load(), 0u);
    }
} // namespace OffloadTests
