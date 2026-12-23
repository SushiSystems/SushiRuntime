/**************************************************************************/
/* test_offload_dispatcher.cpp                                            */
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
 * @file test_offload_dispatcher.cpp
 * @brief Tests OffloadDispatcher: which nodes it sends, declines, holds and refuses, by rule.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/handle/handle_status.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/placement/placement_rule.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/offload_attempts.hpp>
#include <SushiRuntime/offload_coordination/offload_dispatcher.hpp>

#include "offload_rig.hpp"

namespace OffloadTests
{
    namespace
    {
        /** @brief Returns a rule set whose one rule sends every node to the machine @p name. */
        std::shared_ptr<const PlacementRules> rules_naming(const char* name)
        {
            PlacementRule rule;
            rule.match.placement_class = "test.pinned";
            rule.target.machine_name = name;
            auto rules = std::make_shared<PlacementRules>();
            EXPECT_TRUE(rules->add(std::move(rule)));
            return rules;
        }

        /** @brief Returns a rule set whose one rule, "pin", sends every node to K_WORKER_NAME. */
        std::shared_ptr<const PlacementRules> pin_rules(AbsentAction action)
        {
            PlacementRule rule;
            rule.name = "pin";
            rule.match.placement_class = "test.pinned";
            rule.target.machine_name = K_WORKER_NAME;
            rule.if_absent.action = action;
            rule.if_absent.bound = std::chrono::milliseconds(1000);
            auto rules = std::make_shared<PlacementRules>();
            EXPECT_TRUE(rules->add(std::move(rule)));
            return rules;
        }

        /** @brief Returns the captured WARNs that name the "pin" rule and contain @p reason. */
        std::size_t pin_warnings(const TestRunner::LogCapture& log, const std::string& reason)
        {
            const std::vector<TestRunner::CapturedRecord> records = log.records();
            return static_cast<std::size_t>(std::count_if(
                records.begin(), records.end(),
                [&reason](const TestRunner::CapturedRecord& record)
                {
                    return record.level == SushiLog::LogLevel::Warn &&
                           record.message.find("\"pin\"") != std::string::npos &&
                           record.message.find(reason) != std::string::npos;
                }));
        }
    } // namespace

    /** @brief Offers nodes no rule places to a master endpoint with the usual control queue. */
    class Small_OffloadDispatcher : public OffloadRig
    {
        protected:
            /** @brief Returns a node that reads first_ and writes second_ on a worker's kernel. */
            sushi_ptr<Node> known_node()
            {
                return fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
            }
    };

    /** @brief Offers nodes to a master endpoint whose control queue refuses every send. */
    class Small_OffloadDispatcherFullQueue : public FullQueueRig
    {
    };

    /** @brief Tests that a node at the attempt cap is declined and offered again next run. */
    TEST_F(Small_OffloadDispatcher, AttemptCapDeclinesWithoutClearingOffloadable)
    {
        const sushi_ptr<Node> node = known_node();
        mark({node});
        Internal::Graph::OffloadState* const state = node->offload_state();
        state->attempts.store(K_MAXIMUM_OFFLOAD_ATTEMPTS);

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_TRUE(state->offloadable);
        EXPECT_EQ(state->attempts.load(), K_MAXIMUM_OFFLOAD_ATTEMPTS);
        EXPECT_TRUE(offered().empty());
        EXPECT_EQ(policy_->calls(), 0);
        EXPECT_EQ(dispatcher_.statistics().declined, 1u);

        clear_attempts(*node);
        EXPECT_TRUE(dispatcher_.try_offload(*node));
        EXPECT_EQ(offered().size(), 1u);
        EXPECT_EQ(dispatcher_.statistics().offloaded, 1u);
        EXPECT_EQ(pending_.size(), 1u);
    }

    /** @brief Tests that a send the transport refuses leaves no task, no load and a false. */
    TEST_F(Small_OffloadDispatcherFullQueue, RefusedSendUndoesThePendingEntry)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(worker_inflight(), 0u);
        EXPECT_EQ(dispatcher_.statistics().offloaded, 0u);
        EXPECT_EQ(dispatcher_.statistics().declined, 1u);
    }

    /** @brief Tests that a task that does not leave offers the nodes held for its slot again. */
    TEST_F(Small_OffloadDispatcherFullQueue, Regression_ARefusedSendOffersTheHeldNodesAgain)
    {
        returned_.bind(sink_);
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        ASSERT_EQ(held_.hold(*waiting, std::chrono::steady_clock::time_point::max(),
                             held_.releases()),
                  HoldStatus::Held);
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{waiting.get()});
        EXPECT_EQ(held_.size(), 0u);
    }

    /** @brief Tests that nothing is dispatched once the pending table and the directory closed. */
    TEST_F(Small_OffloadDispatcher, StoppedCoordinatorDeclines)
    {
        const sushi_ptr<Node> node = known_node();
        mark({node});

        // With only the table closed the worker is picked, then given back.
        pending_.close();
        EXPECT_FALSE(dispatcher_.try_offload(*node));
        EXPECT_EQ(policy_->calls(), 1);
        EXPECT_EQ(worker_inflight(), 0u);

        directory_.close();
        EXPECT_FALSE(dispatcher_.try_offload(*node));
        EXPECT_EQ(policy_->calls(), 1);
        EXPECT_TRUE(offered().empty());
        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(dispatcher_.statistics().declined, 2u);
        EXPECT_TRUE(node->offload_state()->offloadable);
    }

    /** @brief Tests that a double-buffered node dispatches what its live lists name each step. */
    TEST_F(Small_OffloadDispatcher, DynamicNodeResolvesItsLiveLists)
    {
        const sushi_ptr<Node> node = known_node();
        Internal::Graph::OffloadState& state = node->offload();
        state.live_reads = live_list(1, first_.data());
        state.live_writes = live_list(1, second_.data());
        mark({node});
        ASSERT_TRUE(dispatcher_.try_offload(*node));
        ASSERT_EQ(take_tasks().size(), 1u);

        // The step boundary swaps the two buffers; the baked lists still name the old roles.
        state.live_reads->assign(1, handles_.place(second_.data()));
        state.live_writes->assign(1, handles_.place(first_.data()));
        ASSERT_TRUE(dispatcher_.try_offload(*node));

        const Wire::TaskDispatchMessage before_swap = dispatch_at(0);
        EXPECT_EQ(before_swap.inputs.at(0).id, handles_.place(first_.data()));
        EXPECT_EQ(before_swap.outputs.at(0).id, handles_.place(second_.data()));
        const Wire::TaskDispatchMessage after_swap = dispatch_at(1);
        EXPECT_EQ(after_swap.inputs.at(0).id, handles_.place(second_.data()));
        EXPECT_EQ(after_swap.outputs.at(0).id, handles_.place(first_.data()));
    }

    /** @brief Tests that a worker is not sent a node this step set a window of its own. */
    TEST_F(Small_OffloadDispatcher, Regression_ANodeWithAWindowOfThisStepIsDeclined)
    {
        const sushi_ptr<Node> node = known_node();
        node->baked_width = K_BUFFER_ELEMENTS;
        node->bindings_ = std::make_shared<Internal::Graph::LateBindings>();
        mark({node});
        const std::uint32_t version = version_of(second_.data());

        node->bindings_->count.store(K_BUFFER_ELEMENTS - 1);
        EXPECT_FALSE(dispatcher_.try_offload(*node));
        node->bindings_->count.store(K_BUFFER_ELEMENTS);
        node->bindings_->base.store(1);
        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_TRUE(offered().empty());
        EXPECT_EQ(node->offload_state()->attempts.load(), 0u);
        EXPECT_EQ(version_of(second_.data()), version);
    }

    /** @brief Tests that a late-bound node may leave in a step that runs its whole width. */
    TEST_F(Small_OffloadDispatcher, ALateBoundNodeOverItsWholeWidthMayLeave)
    {
        const sushi_ptr<Node> node = known_node();
        node->baked_width = K_BUFFER_ELEMENTS;
        node->bindings_ = std::make_shared<Internal::Graph::LateBindings>();
        mark({node});

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_EQ(offered().size(), 1u);
    }

    /** @brief Tests that a task whose buffer has no live instance is not sent. */
    TEST_F(Small_OffloadDispatcher, ATaskOverABufferWithNoInstanceIsDeclined)
    {
        const sushi_ptr<Node> node = known_node();
        mark({node});
        ASSERT_EQ(handles_.retire(first_.data()), HandleStatus::Ok);

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_TRUE(offered().empty());
        EXPECT_EQ(worker_inflight(), 0u);
        EXPECT_EQ(pending_.size(), 0u);
    }

    /** @brief Offers nodes whose rule names a worker, with the sink bound. */
    class Small_OffloadDispatcherRules : public Small_OffloadDispatcher
    {
        protected:
            /** @brief Binds the sink a refused node goes to. */
            void SetUp() override
            {
                OffloadRig::SetUp();
                returned_.bind(sink_);
            }

            /** @brief Marks a node the one rule of @p rules won. */
            void mark_placed(const sushi_ptr<Node>& node,
                             const std::shared_ptr<const PlacementRules>& rules)
            {
                node->metadata.placement_rule = 0;
                mark({node}, rules);
            }

            /** @brief Sends a node, takes its task back and returns the worker it went to. */
            PeerID worker_of(Node& node)
            {
                EXPECT_TRUE(dispatcher_.try_offload(node));
                const std::vector<PendingTask> tasks = take_tasks();
                EXPECT_EQ(tasks.size(), 1u);
                clear_attempts(node);
                return tasks.empty() ? PeerID{} : tasks.front().worker;
            }

            /** @brief Returns the message of the only error the sink was given. */
            std::string refusal()
            {
                EXPECT_EQ(sink_.failures().size(), 1u);
                return sink_.failures().empty() ? std::string()
                                                : sink_.failures().front().second.message;
            }

            /** @brief Returns the code of the last error the sink was given. */
            ErrorCode refusal_code()
            {
                EXPECT_FALSE(sink_.failures().empty());
                return sink_.failures().back().second.code;
            }
    };

    /**
     * @brief Tests that two plans marked under different rule sets and run alternately each
     *        place their node by their own set, not by the set of the later marking.
     */
    TEST_F(Small_OffloadDispatcherRules, Regression_EachPlanPlacesByItsOwnRules)
    {
        connect_second_worker();
        const sushi_ptr<Node> first_plan = known_node();
        mark_placed(first_plan, rules_naming(K_WORKER_NAME));
        const sushi_ptr<Node> second_plan = known_node();
        mark_placed(second_plan, rules_naming(K_SECOND_WORKER_NAME));

        EXPECT_EQ(worker_of(*first_plan), worker_peer_);
        EXPECT_EQ(worker_of(*second_plan), second_peer_);
        EXPECT_EQ(worker_of(*first_plan), worker_peer_);
        EXPECT_EQ(worker_of(*second_plan), second_peer_);

        EXPECT_EQ(policy_->calls(), 0);
    }

    /** @brief Tests that a Fail rule naming a worker ends the run of an untagged node. */
    TEST_F(Small_OffloadDispatcherRules, FailRuleRefusesAnUntaggedNodeNamingTheRule)
    {
        const sushi_ptr<Node> node =
            fixed_node(OperationID(0), first_.data(), second_.data());
        mark_placed(node, pin_rules(AbsentAction::Fail));
        ASSERT_TRUE(node->offload_state()->offloadable);

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_EQ(refusal_code(), ErrorCode::InvalidArgument);
        EXPECT_NE(refusal().find("\"pin\""), std::string::npos) << refusal();
        EXPECT_NE(refusal().find("names no operation"), std::string::npos) << refusal();
        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that before a sink is bound a refused node stays with the pool. */
    TEST_F(Small_OffloadDispatcher, AFailRuleWithNoSinkBoundLeavesTheNodeToThePool)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> node =
            fixed_node(OperationID(0), first_.data(), second_.data());
        node->metadata.placement_rule = 0;
        mark({node}, pin_rules(AbsentAction::Fail));

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "No sink is bound"));
        EXPECT_EQ(dispatcher_.statistics().declined, 1u);
    }

    /**
     * @brief Tests that a Local rule naming a worker runs nodes that cannot travel on the master
     *        and logs one WARN per rule and reason.
     */
    TEST_F(Small_OffloadDispatcherRules, LocalRuleRunsNodesThatCannotTravelAndWarnsOnce)
    {
        const TestRunner::LogCapture log;
        const std::shared_ptr<const PlacementRules> rules = pin_rules(AbsentAction::Local);
        const sushi_ptr<Node> untagged =
            fixed_node(OperationID(0), first_.data(), second_.data());
        mark_placed(untagged, rules);
        const sushi_ptr<Node> also_untagged =
            fixed_node(OperationID(0), second_.data(), first_.data());
        mark_placed(also_untagged, rules);
        const sushi_ptr<Node> not_shared =
            fixed_node(K_KNOWN_OPERATION, first_.data(), unshared_.data());
        mark_placed(not_shared, rules);

        EXPECT_FALSE(dispatcher_.try_offload(*untagged));
        EXPECT_FALSE(dispatcher_.try_offload(*also_untagged));
        EXPECT_FALSE(dispatcher_.try_offload(*not_shared));
        EXPECT_FALSE(dispatcher_.try_offload(*untagged)) << "the second step";
        EXPECT_FALSE(dispatcher_.try_offload(*not_shared)) << "the second step";

        EXPECT_EQ(pin_warnings(log, "names no operation"), 1u);
        EXPECT_EQ(pin_warnings(log, "not shared"), 1u);
        EXPECT_TRUE(sink_.failures().empty());
        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that a Fail rule ends the run of its node once every dispatch is spent. */
    TEST_F(Small_OffloadDispatcherRules, AFailRuleRefusesItsNodeWhenItsAttemptsAreSpent)
    {
        const sushi_ptr<Node> node = known_node();
        mark_placed(node, pin_rules(AbsentAction::Fail));
        node->offload_state()->attempts.store(K_MAXIMUM_OFFLOAD_ATTEMPTS);

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_EQ(refusal_code(), ErrorCode::InvalidState);
        EXPECT_NE(refusal().find("\"pin\""), std::string::npos) << refusal();
    }

    /** @brief Tests that a Wait rule runs its node here once every dispatch is spent. */
    TEST_F(Small_OffloadDispatcherRules, AWaitRuleRunsItsNodeHereWhenItsAttemptsAreSpent)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> node = known_node();
        mark_placed(node, pin_rules(AbsentAction::Wait));
        node->offload_state()->attempts.store(K_MAXIMUM_OFFLOAD_ATTEMPTS);

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_EQ(held_.size(), 0u);
        EXPECT_EQ(pin_warnings(log, "every dispatch"), 1u);
        EXPECT_TRUE(sink_.failures().empty());
        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that a node a Fail rule refused at the cap leaves again in the next run. */
    TEST_F(Small_OffloadDispatcherRules, Regression_ARefusedNodeStartsItsNextRunWithNoAttempts)
    {
        const sushi_ptr<Node> node = known_node();
        mark_placed(node, pin_rules(AbsentAction::Fail));
        node->offload_state()->attempts.store(K_MAXIMUM_OFFLOAD_ATTEMPTS);
        ASSERT_TRUE(dispatcher_.try_offload(*node));
        ASSERT_EQ(sink_.failures().size(), 1u);

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_EQ(sink_.failures().size(), 1u);
        EXPECT_EQ(offered().size(), 1u);
    }

    /** @brief Tests that a Fail rule refuses a node that writes only a window of its buffer. */
    TEST_F(Small_OffloadDispatcherRules, FailRuleRefusesANodeThatCoversOnlyAWindow)
    {
        const sushi_ptr<Node> node = known_node();
        node->io_writes_ = {BufferRegion(handles_.place(second_.data()), 0, sizeof(float))};
        mark_placed(node, pin_rules(AbsentAction::Fail));

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_EQ(refusal_code(), ErrorCode::InvalidArgument);
        EXPECT_NE(refusal().find("only some bytes"), std::string::npos) << refusal();
        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that a Fail rule refuses a node this step gave a window of its own. */
    TEST_F(Small_OffloadDispatcherRules, FailRuleRefusesANodeWithAWindowOfThisStep)
    {
        const sushi_ptr<Node> node = known_node();
        node->baked_width = K_BUFFER_ELEMENTS;
        node->bindings_ = std::make_shared<Internal::Graph::LateBindings>();
        node->bindings_->count.store(1);
        mark_placed(node, pin_rules(AbsentAction::Fail));

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_EQ(refusal_code(), ErrorCode::InvalidArgument);
        EXPECT_NE(refusal().find("window of its own"), std::string::npos) << refusal();
        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that a cut node a rule sends elsewhere ends its run under a Fail rule. */
    TEST_F(Small_OffloadDispatcherRules, FailRuleRefusesANodeWhosePartsArePlaced)
    {
        const sushi_ptr<Node> node = known_node();
        node->placed_split = std::make_shared<Internal::Graph::PlacedSplit>();
        mark_placed(node, pin_rules(AbsentAction::Fail));

        EXPECT_TRUE(dispatcher_.try_offload(*node));

        EXPECT_NE(refusal().find("cut it into parts"), std::string::npos) << refusal();
        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that a node no rule places is declined at the cap and never refused. */
    TEST_F(Small_OffloadDispatcherRules, NodeWithoutARuleOutOfAttemptsIsDeclined)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> node = known_node();
        mark({node}, pin_rules(AbsentAction::Fail));
        node->offload_state()->attempts.store(K_MAXIMUM_OFFLOAD_ATTEMPTS);

        EXPECT_FALSE(dispatcher_.try_offload(*node));

        EXPECT_TRUE(sink_.failures().empty());
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
        EXPECT_EQ(dispatcher_.statistics().declined, 1u);
    }
} // namespace OffloadTests
