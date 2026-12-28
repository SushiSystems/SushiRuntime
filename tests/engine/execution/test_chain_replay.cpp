/**************************************************************************/
/* test_chain_replay.cpp                                                  */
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
 * @file test_chain_replay.cpp
 * @brief Tests which chained plans and devices a recording is let to run on, and why the rest are refused.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/task_graph.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/runtime_assembly/context_factory.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/submit_form.hpp>
#include <SushiRuntime/task/task_work.hpp>

#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include "support/handle_table.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Returns work that adds one to an integer on the device; no test runs it. */
    TaskWork add_one(int* value)
    {
        return [value](sycl::handler& handler)
        {
            handler.single_task([value] { *value += 1; });
        };
    }

    /** @brief Compiles @p graph and marks its nodes, in their order, as one chain. */
    CompiledGraph chained(TaskGraph& graph, const std::vector<Node*>& order)
    {
        CompiledGraph plan = graph.compile().value();
        plan.chain.chainable = true;
        plan.chain.order = order;
        return plan;
    }

    /** @brief Returns the refusal of a one-kernel chain whose node submits in @p form. */
    std::string refusal_of_a_kernel_in(SubmitForm form)
    {
        int value = 0;
        const std::vector<BufferRegion> region{TestSupport::region_at(&value)};
        TaskGraph graph;
        Node& node = graph.add_node(add_one(&value), region, region);
        node.submit_form = form;
        const CompiledGraph plan = chained(graph, {&node});
        const char* refused = replay_refusal(plan);
        return refused == nullptr ? std::string() : std::string(refused);
    }

    /**
     * @brief Returns the refusal of a chain of a fixed kernel and a task body that submits in @p
     *        form.
     * @param orders_after Whether the body promises to order its work after the events it is
     *        handed.
     */
    std::string refusal_of_a_body_in(SubmitForm form, bool orders_after)
    {
        int value = 0;
        const std::vector<BufferRegion> region{TestSupport::region_at(&value)};
        TaskGraph graph;
        Node& kernel = graph.add_node(add_one(&value), region, region);
        kernel.submit_form = SubmitForm::Fixed;
        Node& body = graph.add_task(TaskMetadata{}, region, region,
                                    [](sycl::queue&, const std::vector<sycl::event>&)
                                    {
                                        return sycl::event{};
                                    });
        body.submit_form = form;
        body.metadata.orders_after_dependencies = orders_after;
        const CompiledGraph plan = chained(graph, {&kernel, &body});
        const char* refused = replay_refusal(plan);
        return refused == nullptr ? std::string() : std::string(refused);
    }

    /** @brief Stands for a recording of one step whose every launch the driver refuses. */
    class RefusedSteps final : public RecordedSteps
    {
        public:
            /** @brief Returns one. */
            [[nodiscard]] std::size_t steps() const noexcept override
            {
                return 1;
            }

            /**
             * @brief Submits nothing.
             * @throws sycl::exception at every call.
             */
            void submit(sycl::queue& /*queue*/, std::size_t /*before_drain*/) override
            {
                throw sycl::exception(sycl::make_error_code(sycl::errc::runtime),
                                      "the launch was refused");
            }

            /** @brief Says the recording is current. */
            [[nodiscard]] bool is_current() override
            {
                return true;
            }
    };
} // namespace

/** @brief Tests that a plan that does not run as a chain is refused as such. */
TEST(Small_ChainReplay, APlanOffTheChainIsRefused)
{
    int value = 0;
    const std::vector<BufferRegion> region{TestSupport::region_at(&value)};
    TaskGraph graph;
    graph.add_node(add_one(&value), region, region);
    const CompiledGraph plan = graph.compile().value();

    const char* refused = replay_refusal(plan);

    ASSERT_NE(refused, nullptr);
    EXPECT_NE(std::string(refused).find("does not run as a chain"), std::string::npos) << refused;
}

/** @brief Tests that a chain of fixed kernels records. */
TEST(Small_ChainReplay, AFixedKernelRecords)
{
    EXPECT_EQ(refusal_of_a_kernel_in(SubmitForm::Fixed), "");
}

/** @brief Tests that a kernel sized from a device word records, since it launches at its capacity. */
TEST(Small_ChainReplay, ADeviceSizedKernelRecords)
{
    EXPECT_EQ(refusal_of_a_kernel_in(SubmitForm::DeviceSized), "");
}

/** @brief Tests that a kernel reading host state at submit is refused, since a step may change it. */
TEST(Small_ChainReplay, AStepBoundKernelIsRefused)
{
    const std::string refused = refusal_of_a_kernel_in(SubmitForm::StepBound);

    EXPECT_NE(refused.find("reads host state at submit"), std::string::npos) << refused;
}

/**
 * @brief Tests that a task body is refused when it does not promise to submit the same work at
 *        every run.
 */
TEST(Small_ChainReplay, ATaskBodyIsRefused)
{
    const std::string refused = refusal_of_a_body_in(SubmitForm::StepBound, true);

    EXPECT_NE(refused.find("promise to submit the same work"), std::string::npos) << refused;
}

/**
 * @brief Tests that a task body that does not promise to follow the events it is handed is refused.
 */
TEST(Small_ChainReplay, ATaskBodyThatMayIgnoreItsEventsIsRefused)
{
    const std::string refused = refusal_of_a_body_in(SubmitForm::Fixed, false);

    EXPECT_NE(refused.find("promise to order its work"), std::string::npos) << refused;
}

/** @brief Tests that a task body that promises fixed work after the events it is handed records. */
TEST(Small_ChainReplay, ATaskBodyThatSubmitsFixedWorkRecords)
{
    EXPECT_EQ(refusal_of_a_body_in(SubmitForm::Fixed, true), "");
}

/** @brief Tests that a plan whose replay failed keeps no recording and records no other. */
TEST(Medium_ChainReplay, APlanWhoseReplayFailedReplaysNoMore)
{
    const auto context = SushiRuntime::Test::make_context();
    int value = 0;
    const std::vector<BufferRegion> region{TestSupport::region_at(&value)};
    TaskGraph graph;
    Node& node = graph.add_node(add_one(&value), region, region);
    node.submit_form = SubmitForm::Fixed;
    CompiledGraph plan = chained(graph, {&node});
    plan.chain.replay.keep_step(std::make_unique<RefusedSteps>());

    {
        ChainReplay run(*context, plan);
        EXPECT_FALSE(run.submit(1, 1).has_value());
        EXPECT_TRUE(run.finish().has_value()) << "nothing was submitted, so the wait succeeds";
    }

    EXPECT_EQ(plan.chain.replay.step(), nullptr);
    EXPECT_FALSE(prepare_replay(*context, plan));
}

#if defined(SYCL_IMPLEMENTATION_SUSHISYCL)
/** @brief Tests that a graph replays on the CPU of SushiSYCL, whose backend has no driver below it. */
TEST(Medium_ChainReplay, TheCPUOfSushiSYCLReplays)
{
    const sycl::device cpu{sycl::cpu_selector_v};

    EXPECT_TRUE(replays_on(cpu));
}
#endif
