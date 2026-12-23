/**************************************************************************/
/* test_worker_loss.cpp                                                   */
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
 * @file test_worker_loss.cpp
 * @brief Tests that a run ends right when its worker fails, dies or answers too late.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/device_probe/device_probe.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/offload_coordination/offload_attempts.hpp>
#include <SushiRuntime/scripted_worker/scripted_frames.hpp>
#include <SushiRuntime/scripted_worker/scripted_worker.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>

#include "support/background_run.hpp"
#include "support/runtime_environment.hpp"
#include "local_worker.hpp"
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
    /** @brief Tests that a task whose worker falls silent is taken back and finishes locally. */
    TEST(Medium_DistributedE2ETest, WorkerDeathFallsBackToLocal)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 1024;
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
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::FallSilent);
        ClusterOptions options = eager_options();
        options.liveness_timeout = std::chrono::milliseconds(300);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          std::move(options)).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "vec_add_death", a, b, out);
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(run.succeeded(K_WAIT))
            << "execute() did not return after the worker fell silent";

        EXPECT_GE(worker.dispatch_count(), 1u) << "the task never reached the worker";
        EXPECT_GE(cluster.redispatched(), 1u);
        expect_sum(out, a, b);
    }

    /** @brief Tests that the output fence refuses a chunk of an old version and takes a new one. */
    TEST(Medium_DistributedReliabilityTest, StaleWritebackIsFenced)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        constexpr float K_AUTHORITATIVE = 7.0f;
        constexpr float K_POISON = 999.0f;
        constexpr float K_FRESH = 42.0f;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 1.0f);
        USMFloats b(queue, K_COUNT, 2.0f);
        USMFloats out(queue, K_COUNT, K_AUTHORITATIVE);

        InProcessFabric fabric;
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "fenced", a, b, out);
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1));

        const Wire::TaskDispatchMessage dispatch = worker.dispatch(0);
        ASSERT_EQ(dispatch.outputs.size(), 1u);
        const BufferHandle current = dispatch.outputs[0];
        ASSERT_GT(current.version, 1u);
        BufferHandle stale = current;
        stale.version = current.version - 1;

        const std::vector<float> poison(K_COUNT, K_POISON);
        ASSERT_EQ(
            worker.send_stream({output_chunk_frame(dispatch.task_id, stale, bytes_of(poison))}),
            SendStatus::Queued);
        ASSERT_TRUE(eventually([&] { return cluster.stale_writebacks() >= 1; }))
            << "the chunk of the old version was not refused";
        expect_elements(out.data(), out.count(), [](std::size_t) { return K_AUTHORITATIVE; });

        const std::vector<float> fresh(K_COUNT, K_FRESH);
        ASSERT_EQ(
            worker.send_stream({output_chunk_frame(dispatch.task_id, current, bytes_of(fresh)),
                                success_frame(dispatch)}),
            SendStatus::Queued);
        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker's result";

        expect_elements(out.data(), out.count(), [](std::size_t) { return K_FRESH; });
        const ClusterStatistics statistics = cluster.statistics();
        EXPECT_EQ(statistics.stale_writebacks, 1u);
        EXPECT_EQ(statistics.chunks_received, 1u);
        EXPECT_EQ(statistics.redispatched, 0u);
        EXPECT_EQ(worker.refused_sends(), 0);
    }

    /**
     * @brief Tests that a worker killed after its output landed but before its result is
     *        recovered by running the producer again, and the bytes equal an undisturbed run.
     */
    TEST(Medium_DistributedReliabilityTest, AWorkerKilledMidRunIsRecoveredWithUndisturbedBytes)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 256;
        constexpr float K_POISON = 999.0f;
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);

        std::vector<float> undisturbed;
        {
            std::atomic<int> worker_runs{0};
            USMFloats a(queue, K_COUNT, 0.0f);
            USMFloats b(queue, K_COUNT, 0.0f);
            USMFloats out(queue, K_COUNT, K_UNWRITTEN);
            a.ramp(1.0f);
            b.ramp(2.0f);

            InProcessFabric fabric;
            LocalWorker worker(InProcessTransport::make_worker(fabric),
                               vec_add_kernels(worker_runs));
            Cluster cluster = Cluster::attach(master_runtime,
                                              InProcessTransport::make_master(fabric),
                                              eager_options()).value();
            ASSERT_TRUE(worker.start());
            ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
            share(cluster, a);
            share(cluster, b);
            share(cluster, out);

            auto graph = master_runtime.graph();
            add_vec_add(graph, "undisturbed", a, b, out);
            graph.run().value();
            ASSERT_EQ(worker_runs.load(), 1) << "the undisturbed run did not use its worker";
            undisturbed.assign(out.data(), out.data() + out.count());
            worker.stop();
        }

        USMFloats a(queue, K_COUNT, 0.0f);
        USMFloats b(queue, K_COUNT, 0.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);
        a.ramp(1.0f);
        b.ramp(2.0f);

        InProcessFabric fabric;
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        ClusterOptions options = eager_options();
        options.liveness_timeout = std::chrono::milliseconds(300);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          std::move(options)).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "killed", a, b, out);
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1));

        // The worker's output lands whole at the current version, then the worker dies.
        const Wire::TaskDispatchMessage dispatch = worker.dispatch(0);
        ASSERT_EQ(dispatch.outputs.size(), 1u);
        const std::vector<float> poison(K_COUNT, K_POISON);
        ASSERT_EQ(worker.send_stream({output_chunk_frame(dispatch.task_id, dispatch.outputs[0],
                                                         bytes_of(poison))}),
                  SendStatus::Queued);
        ASSERT_TRUE(eventually([&] { return cluster.statistics().chunks_received >= 1; }))
            << "the output chunk never reached the master";
        worker.kill();

        ASSERT_TRUE(run.succeeded(K_WAIT)) << "execute() did not return after the worker died";
        EXPECT_GE(cluster.redispatched(), 1u) << "the producer did not run again";
        ASSERT_EQ(out.count(), undisturbed.size());
        EXPECT_EQ(std::memcmp(out.data(), undisturbed.data(), undisturbed.size() * sizeof(float)),
                  0)
            << "the recovered bytes differ from the undisturbed run";
    }

    /** @brief Tests that a task whose input chunks are all lost fails remotely and runs locally. */
    TEST(Medium_DistributedReliabilityTest, LostBufferPushIsRedispatchedAndTheRunReturns)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 64;
        std::atomic<int> worker_runs{0};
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
        fabric.set_fault_policy([](const FaultedFrame& frame)
        {
            const bool is_pull_reply = frame.direction == FrameDirection::MasterToWorker &&
                                       frame.type == MessageType::BufferChunk;
            return is_pull_reply ? FaultAction::Drop : FaultAction::Deliver;
        });

        WorkerAgentOptions worker_options;
        worker_options.pull_idle_timeout = std::chrono::milliseconds(200);
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs),
                           std::move(worker_options));
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "vec_add_lost_chunks", a, b, out);
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(run.succeeded(K_WAIT))
            << "execute() did not return although the worker's pull timed out";

        EXPECT_EQ(worker_runs.load(), 0) << "the kernel ran without its inputs";
        EXPECT_GE(worker.statistics().tasks_failed_input_unavailable, 1u);
        EXPECT_GE(cluster.redispatched(), 1u);
        expect_sum(out, a, b);

        worker.stop();
    }

    /** @brief Tests that the attempt cap of one run does not keep a node local in the next run. */
    TEST(Medium_DistributedE2ETest, AttemptCapDoesNotOutliveTheRun)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 128;
        constexpr std::size_t K_RUNS = 2;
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
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Fail);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "always_fails_remotely", a, b, out);
        ASSERT_TRUE(graph.compile());

        // Every dispatch fails on the worker, so each run spends the cap and then runs locally.
        for (std::size_t round = 1; round <= K_RUNS; ++round)
        {
            SCOPED_TRACE(round);
            out.fill(K_UNWRITTEN);
            BackgroundRun run(graph);
            const bool is_finished = run.succeeded(K_WAIT);
            const ClusterStatistics seen = cluster.statistics();
            ASSERT_TRUE(is_finished)
                << "dispatches " << worker.dispatch_count() << ", offloaded " << seen.offloaded
                << ", declined " << seen.declined << ", redispatched " << seen.redispatched
                << ", pending " << seen.pending_tasks << ", alive " << seen.alive_workers;

            expect_sum(out, a, b);
            EXPECT_EQ(worker.dispatch_count(), round * K_MAXIMUM_OFFLOAD_ATTEMPTS);
            EXPECT_EQ(cluster.declined(), round);
            EXPECT_EQ(cluster.redispatched(), round * K_MAXIMUM_OFFLOAD_ATTEMPTS);
        }
    }
} // namespace
