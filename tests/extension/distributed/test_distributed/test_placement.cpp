/**************************************************************************/
/* test_placement.cpp                                                     */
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
 * @file test_placement.cpp
 * @brief Tests that a placement rule sends its nodes to the machine and device it names.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/placement_class.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/machine/node_label.hpp>
#include <SushiRuntime/machine/operating_system.hpp>
#include <SushiRuntime/placement/placement_rule.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>
#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/device_probe/device_probe.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/cluster_load/in_memory_offload_policy.hpp>
#include <SushiRuntime/scripted_worker/scripted_frames.hpp>
#include <SushiRuntime/scripted_worker/scripted_worker.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiLog/log/log_level.hpp>
#include <SushiLog/log/log_calls.hpp>
#include <SushiLog/log/log_record.hpp>
#include <SushiLog/log/log_sink.hpp>

#include "support/background_run.hpp"
#include "support/runtime_environment.hpp"
#include "usm_floats.hpp"
#include "vector_add.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;
using namespace SushiRuntime::Literals;
using namespace SushiRuntime::Distributed;
using namespace DistributedTests;
using TestSupport::BackgroundRun;

namespace
{
    /** @brief Names the placement class the rule tests pin. */
    constexpr auto K_PINNED = "test.pinned"_class;

    /** @brief Holds the placement key the rule tests pin. */
    constexpr std::uint64_t K_PINNED_KEY = 7;

    /** @brief Holds the memory of a scripted worker's CPU. */
    constexpr std::uint64_t K_SCRIPTED_CPU_MEMORY = 32ull << 30;

    /** @brief Holds the memory of a scripted worker's GPU. */
    constexpr std::uint64_t K_SCRIPTED_GPU_MEMORY = 8ull << 30;

    /** @brief Returns the facts of a worker with a CPU, then a GPU, and one zone label. */
    NodeFacts two_device_facts(const char* name, const char* zone)
    {
        NodeFacts facts;
        facts.name = name;
        facts.operating_system = OperatingSystem::Linux;
        facts.labels = {NodeLabel{"zone", zone}};
        facts.devices = {DeviceFacts{DeviceKind::CPU, "Test CPU", K_SCRIPTED_CPU_MEMORY},
                         DeviceFacts{DeviceKind::GPU, "Test GPU", K_SCRIPTED_GPU_MEMORY}};
        return facts;
    }

    /** @brief Returns a rule that matches K_PINNED with K_PINNED_KEY, for a test to target. */
    PlacementRule pinned_rule()
    {
        PlacementRule rule;
        rule.name = "pin";
        rule.match.placement_class = "test.pinned";
        rule.match.key = K_PINNED_KEY;
        return rule;
    }

    /** @brief Returns the options of a node the class and key of pinned_rule() match. */
    NodeOptions pinned_options()
    {
        NodeOptions options;
        options.placement_class = K_PINNED;
        options.placement_key = K_PINNED_KEY;
        return options;
    }

    /** @brief Puts one rule in force on a runtime; the test fails when the rule is refused. */
    void set_rule(const Runtime& runtime, PlacementRule rule)
    {
        PlacementRules rules;
        ASSERT_TRUE(rules.add(std::move(rule)));
        ASSERT_TRUE(runtime.set_placement_rules(std::move(rules)));
    }

    /**
     * @brief Runs a node a rule pins to the machine part of @p target on the GPU of the
     *        worker it names, while a decoy worker that registered first stays idle.
     */
    void expect_pinned_to_second_worker(PlacementTarget target)
    {
        constexpr std::size_t K_COUNT = 16;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        Cluster cluster =
            Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                            eager_options()).value();
        ScriptedWorker decoy(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        decoy.report(two_device_facts("decoy", "a"));
        ASSERT_TRUE(decoy.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        ScriptedWorker pinned(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        pinned.report(two_device_facts("rack-7-gpu", "b"));
        ASSERT_TRUE(pinned.start());
        ASSERT_TRUE(cluster.wait_for_workers(2, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target = std::move(target);
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "pinned", a, b, out, pinned_options());
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(pinned.wait_for_dispatches(1)) << "the node did not reach the named worker";

        const Wire::TaskDispatchMessage dispatch = pinned.dispatch(0);
        EXPECT_EQ(dispatch.device_index, 1u) << "the rule's device part picks the GPU";
        ASSERT_EQ(pinned.send_stream(whole_result(dispatch)), SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's result";
        EXPECT_EQ(decoy.dispatch_count(), 0u);
        EXPECT_EQ(cluster.offloaded(), 1u);
    }

    /**
     * @brief Runs an untagged node a rule sends to a live worker, under @p action, and
     *        returns the run's result; @p warnings gets every WARN of the run.
     */
    Result<RunReport> run_untagged_pinned_node(AbsentAction action, const USMFloats& out,
                                               Runtime& master_runtime,
                                               std::vector<std::string>& warnings)
    {
        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime,
                                          InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        EXPECT_TRUE(worker.start());
        EXPECT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        rule.if_absent.action = action;
        set_rule(master_runtime, std::move(rule));

        std::vector<std::string>* const sink_target = &warnings;
        SushiLog::set_log_synchronous(true);
        SushiLog::set_log_sink([sink_target](const SushiLog::LogRecord& record)
        {
            if (record.level == SushiLog::LogLevel::Warn)
                sink_target->push_back(std::string(record.text));
        });

        auto graph = master_runtime.graph();
        add_local_fill(graph, "stranded", out, 1.0f, pinned_options());
        Result<RunReport> ran = graph.run();
        SushiLog::set_log_sink(nullptr);

        EXPECT_EQ(worker.dispatch_count(), 0u);
        EXPECT_EQ(cluster.offloaded(), 0u);
        return ran;
    }

    /** @brief Tests that a rule pins a class and key to the worker its machine_name names. */
    TEST(Medium_DistributedPlacementTest, RulePinsANodeToTheWorkerItNames)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        PlacementTarget target;
        target.machine_name = "rack-7-gpu";
        target.device_kind = DeviceKind::GPU;
        expect_pinned_to_second_worker(std::move(target));
    }

    /** @brief Tests that a rule pins a class and key to the worker its machine_label names. */
    TEST(Medium_DistributedPlacementTest, RulePinsANodeToTheWorkerItsLabelNames)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        PlacementTarget target;
        target.machine_label = NodeLabel{"zone", "b"};
        target.device_index = 1;
        expect_pinned_to_second_worker(std::move(target));
    }

    /**
     * @brief Tests that Wait holds a node while its worker is absent and sends it on registration.
     */
    TEST(Medium_DistributedPlacementTest, WaitHoldsTheNodeUntilTheWorkerRegisters)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        // The bound outlasts the registration below by far; the test waits on events, not on it.
        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        rule.if_absent.action = AbsentAction::Wait;
        rule.if_absent.bound = std::chrono::duration_cast<std::chrono::milliseconds>(K_WAIT);
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "waits", a, b, out, pinned_options());
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(eventually([&] { return cluster.statistics().held_nodes == 1; }))
            << "the node was not held while its worker was absent";

        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(worker.wait_for_dispatches(1)) << "the held node did not reach the worker";

        EXPECT_EQ(cluster.statistics().held_nodes, 0u);
        EXPECT_EQ(worker.dispatch(0).device_index, 0u) << "a rule with no device part names 0";
        ASSERT_EQ(worker.send_stream(whole_result(worker.dispatch(0))), SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's result";
        EXPECT_EQ(cluster.offloaded(), 1u);
    }

    /** @brief Tests that Wait runs the node on the master once its bound passes. */
    TEST(Medium_DistributedPlacementTest, WaitRunsTheNodeLocallyOnceTheBoundPasses)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        constexpr std::chrono::milliseconds K_BOUND{30};
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 0.0f);
        USMFloats b(queue, K_COUNT, 0.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);
        a.ramp(1.0f);
        b.ramp(2.0f);

        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        rule.if_absent.action = AbsentAction::Wait;
        rule.if_absent.bound = K_BOUND;
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "waits_out", a, b, out, pinned_options());
        ASSERT_TRUE(graph.compile());
        const auto started = std::chrono::steady_clock::now();
        BackgroundRun run(graph);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the bound passed";

        EXPECT_GE(std::chrono::steady_clock::now() - started, K_BOUND)
            << "the node ran before its bound passed";
        expect_sum(out, a, b);
        EXPECT_EQ(cluster.offloaded(), 0u);
        EXPECT_EQ(cluster.statistics().held_nodes, 0u);
    }

    /** @brief Tests that Fail ends the run with an error that names the rule and the target. */
    TEST(Medium_DistributedPlacementTest, FailEndsTheRunNamingTheRuleAndTheTarget)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        rule.if_absent.action = AbsentAction::Fail;
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "fails", a, b, out, pinned_options());
        const Result<RunReport> ran = graph.run();
        ASSERT_FALSE(ran) << "the run returned no error";
        EXPECT_EQ(ran.error().code, ErrorCode::InvalidState);
        EXPECT_NE(ran.error().message.find("\"pin\""), std::string::npos) << ran.error().message;
        EXPECT_NE(ran.error().message.find("machine \"rack-7-gpu\""), std::string::npos)
            << ran.error().message;
        expect_elements(out.data(), out.count(), [](std::size_t) { return K_UNWRITTEN; });
        EXPECT_EQ(cluster.offloaded(), 0u);
    }

    /** @brief Tests that Fail ends the run of an untagged node a rule sends to a live worker. */
    TEST(Medium_DistributedPlacementTest, FailEndsTheRunOfANodeThatCannotTravel)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        USMFloats out(master_context.devices().queue(0), 16, K_UNWRITTEN);

        std::vector<std::string> warnings;
        const Result<RunReport> ran =
            run_untagged_pinned_node(AbsentAction::Fail, out, master_runtime, warnings);
        ASSERT_FALSE(ran) << "the run returned no error";
        EXPECT_EQ(ran.error().code, ErrorCode::InvalidArgument);
        EXPECT_NE(ran.error().message.find("\"pin\""), std::string::npos) << ran.error().message;
        EXPECT_NE(ran.error().message.find("names no operation"), std::string::npos)
            << ran.error().message;
        expect_elements(out.data(), out.count(), [](std::size_t) { return K_UNWRITTEN; });
    }

    /**
     * @brief Tests that Local runs an untagged node a rule sends to a live worker on the master
     *        and logs one WARN naming the rule, the node and the reason.
     */
    TEST(Medium_DistributedPlacementTest, LocalRunsANodeThatCannotTravelAndWarnsOnce)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        USMFloats out(master_context.devices().queue(0), 16, K_UNWRITTEN);

        std::vector<std::string> warnings;
        const Result<RunReport> ran =
            run_untagged_pinned_node(AbsentAction::Local, out, master_runtime, warnings);
        ASSERT_TRUE(ran) << ran.error().message;
        expect_elements(out.data(), out.count(),
                        [](std::size_t index) { return 1.0f + static_cast<float>(index); });

        const auto is_stranding = [](const std::string& text)
        {
            return text.find("\"pin\"") != std::string::npos &&
                   text.find("\"stranded\"") != std::string::npos &&
                   text.find("names no operation") != std::string::npos;
        };
        EXPECT_EQ(std::count_if(warnings.begin(), warnings.end(), is_stranding), 1);
    }

    /**
     * @brief Tests that a 50 ms rule deadline reaps before the monitor's 250 ms period ends.
     *
     * The slack, 150 ms past the deadline, still ends 50 ms before the first periodic pass.
     */
    TEST(Medium_DistributedPlacementTest, Regression_ARuleDeadlineReapsBeforeTheMonitorPeriod)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        constexpr std::chrono::milliseconds K_RULE_DEADLINE{50};
        constexpr std::chrono::milliseconds K_SLACK{150};
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 0.0f);
        USMFloats b(queue, K_COUNT, 0.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);
        a.ramp(1.0f);
        b.ramp(2.0f);

        // Long timeouts leave the monitor its 250 ms ceiling as the period.
        InProcessFabric fabric;
        ClusterOptions options = eager_options();
        options.liveness_timeout = std::chrono::milliseconds(60000);
        options.task_deadline = std::chrono::milliseconds(60000);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          std::move(options)).value();
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::FallSilent);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        rule.deadline = K_RULE_DEADLINE;
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "deadline", a, b, out, pinned_options());
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1)) << "the node did not reach the worker";
        const auto dispatched = std::chrono::steady_clock::now();
        ASSERT_TRUE(eventually([&] { return cluster.statistics().tasks_reaped_deadline >= 1; }))
            << "the rule's deadline reaped nothing";
        const auto reaped = std::chrono::steady_clock::now();
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "the rule's deadline did not take the task back";

        EXPECT_LT(reaped - dispatched, K_RULE_DEADLINE + K_SLACK)
            << "the reap waited for the monitor's period, not for the task's deadline";
        expect_sum(out, a, b);
    }

    /** @brief Tests that a busy target holds its nodes for its own slots instead of the master. */
    TEST(Medium_DistributedPlacementTest, BusyTargetRunsBothNodesOneAfterTheOther)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        constexpr float K_FROM_WORKER = 42.0f;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats first_out(queue, K_COUNT, K_UNWRITTEN);
        USMFloats second_out(queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        worker.limit_jobs(1);
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, first_out);
        share(cluster, second_out);

        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "first", a, b, first_out, pinned_options());
        add_vec_add(graph, "second", a, b, second_out, pinned_options());
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1));
        ASSERT_TRUE(eventually([&] { return cluster.statistics().held_nodes == 1; }))
            << "the second node was not held for the busy worker";
        EXPECT_EQ(worker.dispatch_count(), 1u);

        // A whole result writes K_FROM_WORKER, which the master's own sum never gives.
        const std::vector<float> written(K_COUNT, K_FROM_WORKER);
        const auto answer = [&](std::size_t index)
        {
            const Wire::TaskDispatchMessage dispatch = worker.dispatch(index);
            return worker.send_stream({output_chunk_frame(dispatch.task_id, dispatch.outputs[0],
                                                          bytes_of(written)),
                                       success_frame(dispatch)});
        };
        ASSERT_EQ(answer(0), SendStatus::Queued);
        ASSERT_TRUE(worker.wait_for_dispatches(2)) << "the freed slot did not take the held node";
        ASSERT_EQ(answer(1), SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's results";

        EXPECT_EQ(cluster.offloaded(), 2u);
        EXPECT_EQ(cluster.statistics().redispatched, 0u);
        const auto from_worker = [](std::size_t) { return K_FROM_WORKER; };
        expect_elements(first_out.data(), first_out.count(), from_worker);
        expect_elements(second_out.data(), second_out.count(), from_worker);
    }

    /** @brief Tests that a rule set that matches no node leaves the policy to pick, on device 0. */
    TEST(Medium_DistributedPlacementTest, UnmatchedNodeIsPlacedByThePolicy)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);

        const auto policy = std::make_shared<InMemoryOffloadPolicy>();
        ClusterOptions options = eager_options();
        options.policy = policy;
        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          std::move(options))
                              .value();
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.match.key = K_PINNED_KEY + 1;
        rule.target.machine_name = "rack-7-gpu";
        rule.target.device_index = 1;
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "unmatched", a, b, out, pinned_options());
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1));
        EXPECT_EQ(worker.dispatch(0).device_index, 0u);
        ASSERT_EQ(worker.send_stream(whole_result(worker.dispatch(0))), SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's result";
        EXPECT_EQ(policy->calls(), 1) << "the policy did not decide the node";
    }

    /** @brief Tests that a device-only GPU rule on a CPU-only master offloads to a GPU worker. */
    TEST(Medium_DistributedPlacementTest, Regression_ADeviceOnlyRuleTheMasterLacksOffloads)
    {
        RuntimeConfig cpu_only;
        cpu_only.devices.include_gpu = false;
        cpu_only.devices.include_accelerator = false;
        Result<Runtime> created = Runtime::create(cpu_only);
        if (!created)
            GTEST_SKIP() << "SYCL reports no CPU device.";
        Runtime master_runtime = std::move(*created);

        constexpr std::size_t K_COUNT = 16;
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        // The buffers are borrowed in this test's runtime, so the cluster shares those handles.
        USMFloats a(master_runtime, queue, K_COUNT, 1.0f);
        USMFloats b(master_runtime, queue, K_COUNT, 2.0f);
        USMFloats out(master_runtime, queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target.device_kind = DeviceKind::GPU;
        set_rule(master_runtime, std::move(rule));

        auto graph = master_runtime.graph();
        add_vec_add(graph, "gpu_only", a, b, out, pinned_options());
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1)) << "the master kept a node it has no GPU for";
        EXPECT_EQ(worker.dispatch(0).device_index, 1u) << "the worker's GPU is its device 1";
        ASSERT_EQ(worker.send_stream(whole_result(worker.dispatch(0))), SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's result";
        EXPECT_EQ(cluster.offloaded(), 1u);
    }

    /** @brief Tests that a region's node in a scope reaches the worker its rule names. */
    TEST(Medium_DistributedPlacementTest, Regression_ARegionsNodeInAScopeReachesTheNamedWorker)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        worker.report(two_device_facts("rack-7-gpu", "a"));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        PlacementRule rule = pinned_rule();
        rule.target.machine_name = "rack-7-gpu";
        rule.target.device_index = 1;
        set_rule(master_runtime, std::move(rule));

        NodeOptions options;
        options.name = "in_region";
        options.operation = K_VEC_ADD;
        auto world = master_runtime.dynamic_graph();
        world.region(0).recorder().within(
            master_runtime.placement_scope(K_PINNED, K_PINNED_KEY),
            [&a, &b, &out, &options](Recorder& in_scope)
            {
                const BufferRegion a_region =
                    in_scope.borrowed_region(a.data(), a.count() * sizeof(float)).value();
                const BufferRegion b_region =
                    in_scope.borrowed_region(b.data(), b.count() * sizeof(float)).value();
                const BufferRegion out_region =
                    in_scope.borrowed_region(out.data(), out.count() * sizeof(float)).value();
                in_scope.task(Access(Reads(a_region, b_region), Writes(out_region)),
                              [](sycl::queue&, const std::vector<sycl::event>&)
                              {
                                  return sycl::event{};
                              },
                              options);
            });
        BackgroundRun run(world);
        ASSERT_TRUE(worker.wait_for_dispatches(1)) << "the region's node did not reach the worker";
        EXPECT_EQ(worker.dispatch(0).device_index, 1u);
        ASSERT_EQ(worker.send_stream(whole_result(worker.dispatch(0))), SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's result";
        EXPECT_EQ(cluster.offloaded(), 1u);
    }
} // namespace
