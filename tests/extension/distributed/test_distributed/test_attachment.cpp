/**************************************************************************/
/* test_attachment.cpp                                                    */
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
 * @file test_attachment.cpp
 * @brief Tests attaching, sharing, detaching and stopping a cluster on a runtime.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/task/offload_coordinator.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/device_probe/device_probe.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/scripted_worker/scripted_worker.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/shared_secret.hpp>
#include <SushiRuntime/distributed/tcp_transport.hpp>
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
    /**
     * @brief Returns whether @p transport was never started, then stops it.
     *
     * A transport starts once, so a first start() that answers Ok shows that nothing started
     * it before.
     */
    bool was_never_started(Transport& transport)
    {
        RecordingTransportEvents probe;
        const bool is_fresh = transport.start(probe).status == TransportStatus::Ok;
        transport.stop();
        return is_fresh;
    }

    /** @brief Tests detach() and the displacement of one master by a later attach(). */
    TEST(Medium_DistributedE2ETest, ClusterDetachAndDisplacement)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);

        const auto attach_master = [&master_runtime](InProcessFabric& fabric)
        {
            return Cluster::attach(master_runtime, InProcessTransport::make_master(fabric)).value();
        };

        // An earlier test's dropped handle leaves its master attached; this attach displaces it.
        {
            InProcessFabric clearing_fabric;
            Cluster clearing = attach_master(clearing_fabric);
            clearing.detach();
        }
        ASSERT_EQ(master_context.offload(), nullptr);

        InProcessFabric first_fabric;
        Cluster first = attach_master(first_fabric);
        EXPECT_NE(master_context.offload(), nullptr);

        first.detach();
        EXPECT_EQ(master_context.offload(), nullptr);
        first.detach();
        EXPECT_EQ(master_context.offload(), nullptr) << "a second detach() must do nothing";

        InProcessFabric second_fabric;
        Cluster second = attach_master(second_fabric);
        const OffloadCoordinator* second_installed = master_context.offload();
        ASSERT_NE(second_installed, nullptr);

        InProcessFabric third_fabric;
        Cluster third = attach_master(third_fabric);
        const OffloadCoordinator* third_installed = master_context.offload();
        ASSERT_NE(third_installed, nullptr);
        EXPECT_NE(third_installed, second_installed);

        second.detach();
        EXPECT_EQ(master_context.offload(), third_installed)
            << "a displaced handle removed the master that replaced it";

        // A dropped handle leaves its master attached, and the runtime is the program's shared one.
        third.detach();
        EXPECT_EQ(master_context.offload(), nullptr);
    }

    /** @brief Tests that a handle outlives its runtime and that its detach() then does nothing. */
    TEST(Medium_DistributedE2ETest, ClusterHandleOutlivesRuntime)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        InProcessFabric fabric;
        std::optional<Runtime> master_runtime(Runtime::create().value());
        Cluster cluster =
            Cluster::attach(*master_runtime, InProcessTransport::make_master(fabric)).value();
        const Cluster copy = cluster;

        master_runtime.reset();

        cluster.detach();
        EXPECT_EQ(copy.alive_workers(), 0u);
        EXPECT_EQ(copy.offloaded(), 0u);
    }

    /** @brief Tests that stopping the master returns a task still out on a worker to the run. */
    TEST(Medium_DistributedE2ETest, StopResubmitsPendingNodes)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 128;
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
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "held_by_worker", a, b, out);
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1));
        EXPECT_EQ(cluster.statistics().pending_tasks, 1u);

        master_context.offload()->stop();

        ASSERT_TRUE(run.succeeded(K_WAIT))
            << "the run hung on a node the stopped master still held";
        expect_sum(out, a, b);
        const ClusterStatistics statistics = cluster.statistics();
        EXPECT_EQ(statistics.offloaded, 1u);
        EXPECT_EQ(statistics.redispatched, 1u);
        EXPECT_EQ(statistics.pending_tasks, 0u);
    }

    /** @brief Tests that a stopped master offloads nothing and the graph runs locally. */
    TEST(Medium_DistributedE2ETest, TryOffloadAfterStopRunsLocally)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 128;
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
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "after_stop", a, b, out);
        // The plan is built while the master runs, so its node is one the scheduler offers.
        ASSERT_TRUE(graph.compile());

        master_context.offload()->stop();

        BackgroundRun run(graph);
        ASSERT_TRUE(run.succeeded(K_WAIT));

        EXPECT_EQ(worker_runs.load(), 0);
        EXPECT_EQ(cluster.offloaded(), 0u);
        EXPECT_GE(cluster.declined(), 1u);
        expect_sum(out, a, b);

        worker.stop();
    }

    /** @brief Tests that an attach whose transport does not start throws and installs nothing. */
    TEST(Medium_DistributedE2ETest, AttachStartFailureLeavesNothingInstalled)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        // An earlier test may leave its master attached; a refused attach leaves it as it was.
        const OffloadCoordinator* const installed_before = master_context.offload();
        InProcessFabric taken_fabric;
        RecordingTransportEvents taken_events;
        const std::shared_ptr<InProcessTransport> transport =
            InProcessTransport::make_master(taken_fabric);
        ASSERT_TRUE(transport->start(taken_events).is_ok());
        // A transport starts once, so the attach below meets the refusal a second start gives.
        const std::string refusal = transport->start(taken_events).message;
        ASSERT_FALSE(refusal.empty());

        const Result<Cluster> attached = Cluster::attach(master_runtime, transport);
        ASSERT_FALSE(attached.has_value())
            << "attach() returned a cluster although the transport did not start";
        const std::string message = attached.error().message;

        EXPECT_NE(message.find(refusal), std::string::npos) << "the error says: " << message;
        EXPECT_EQ(master_context.offload(), installed_before);

        InProcessFabric fabric;
        Cluster cluster =
            Cluster::attach(master_runtime, InProcessTransport::make_master(fabric)).value();
        EXPECT_NE(master_context.offload(), nullptr)
            << "the context takes no master after a failure";
        cluster.detach();
    }

    /** @brief Tests that attach() refuses an empty secret on an address other machines reach. */
    TEST(Medium_DistributedE2ETest, RefusesAnEmptySecretOnAnAddressOthersReach)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        // An earlier test may leave its master attached; a refused attach leaves it as it was.
        const OffloadCoordinator* const installed_before = master_context.offload();
        TCPMasterOptions open;
        open.bind = Endpoint{"0.0.0.0", 0};

        const Result<Cluster> refused =
            Cluster::attach(master_runtime, TCPTransport::make_master(std::move(open)));

        ASSERT_FALSE(refused.has_value());
        EXPECT_NE(refused.error().message.find("secret is empty"), std::string::npos)
            << "the error says: " << refused.error().message;
        EXPECT_EQ(master_context.offload(), installed_before);

        const std::vector<std::uint8_t> key(SharedSecret::K_MINIMUM_BYTES, 0x42);
        TCPMasterOptions sealed;
        sealed.bind = Endpoint{"0.0.0.0", 0};
        sealed.secret =
            SharedSecret::from_bytes(span<const std::uint8_t>(key.data(), key.size())).value();
        const std::shared_ptr<TCPTransport> exposed = TCPTransport::make_master(std::move(sealed));
        Cluster cluster = Cluster::attach(master_runtime, exposed).value();
        EXPECT_FALSE(was_never_started(*exposed)) << "the attach did not start the transport";
        EXPECT_NE(master_context.offload(), nullptr);
        cluster.detach();
    }

    /** @brief Tests that an attach on another master's transport is refused, installing nothing. */
    TEST(Medium_DistributedE2ETest, AttachOnAStartedTransportIsRefused)
    {
        Runtime& first_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& first_context =
            SushiRuntime::Internal::ContextAccess::context(first_runtime);
        Runtime second_runtime = Runtime::create().value();
        RuntimeContext& second_context =
            SushiRuntime::Internal::ContextAccess::context(second_runtime);
        InProcessFabric fabric;
        const std::shared_ptr<InProcessTransport> transport =
            InProcessTransport::make_master(fabric);
        Cluster first = Cluster::attach(first_runtime, transport).value();
        const OffloadCoordinator* const installed = first_context.offload();

        EXPECT_FALSE(Cluster::attach(second_runtime, transport).has_value());

        EXPECT_EQ(second_context.offload(), nullptr);
        EXPECT_EQ(first_context.offload(), installed);
        first.detach();
    }

    /** @brief Tests that a refused second attach leaves the first master's transport running. */
    TEST(Medium_DistributedE2ETest, AttachOnAStartedTransportLeavesTheFirstMasterServing)
    {
        std::atomic<int> worker_runs{0};
        Runtime& first_runtime = TestSupport::RuntimeEnvironment::runtime();
        Runtime second_runtime = Runtime::create().value();
        InProcessFabric fabric;
        const std::shared_ptr<InProcessTransport> transport =
            InProcessTransport::make_master(fabric);
        Cluster first = Cluster::attach(first_runtime, transport).value();
        ASSERT_FALSE(Cluster::attach(second_runtime, transport).has_value());

        // A worker registers only with a master whose transport still runs.
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        ASSERT_TRUE(worker.start());
        EXPECT_TRUE(first.wait_for_workers(1, K_WAIT))
            << "the failed attach stopped the transport of the master attached before";

        worker.stop();
        first.detach();
    }

    /**
     * @brief Tests that detach() ends a worker in order, with no warning on either side.
     *
     * The master closed the connection without a word, so the worker ended as MasterLost.
     */
    TEST(Medium_DistributedE2ETest, Regression_ADetachedClusterEndsItsWorkerInOrder)
    {
        std::atomic<int> worker_runs{0};
        const std::shared_ptr<TCPTransport> listener = TCPTransport::make_master();
        Cluster cluster =
            Cluster::attach(TestSupport::RuntimeEnvironment::runtime(), listener).value();
        TCPWorkerOptions once;
        once.reconnect = false;
        LocalWorker worker(TCPTransport::make_worker(listener->local_endpoint(), std::move(once)),
                           vec_add_kernels(worker_runs));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        const TestRunner::LogCapture log;

        cluster.detach();

        EXPECT_EQ(worker.wait_for_end(K_WAIT), WorkerEnd::MasterLeft);
        EXPECT_EQ(cluster.statistics().peers_lost, 0u);
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
        worker.stop();
    }

    /** @brief Tests that a detached handle reports no worker, no kernel and no reached count. */
    TEST(Medium_DistributedE2ETest, DetachedClusterReportsNoWorkers)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        std::atomic<int> worker_runs{0};
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        InProcessFabric fabric;
        LocalWorker first(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        LocalWorker second(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        Cluster cluster =
            Cluster::attach(master_runtime, InProcessTransport::make_master(fabric)).value();
        ASSERT_TRUE(first.start());
        ASSERT_TRUE(second.start());
        ASSERT_TRUE(cluster.wait_for_workers(2, K_WAIT));
        ASSERT_TRUE(cluster.supports(K_VEC_ADD));
        const Cluster copy = cluster;

        cluster.detach();

        EXPECT_FALSE(cluster.wait_for_workers(2, std::chrono::milliseconds(100)))
            << "a detached handle reached the count of the workers it had";
        EXPECT_EQ(cluster.alive_workers(), 0u);
        EXPECT_FALSE(cluster.supports(K_VEC_ADD));

        const ClusterStatistics statistics = copy.statistics();
        EXPECT_EQ(statistics.alive_workers, 0u);
        EXPECT_EQ(statistics.pending_tasks, 0u);
        EXPECT_TRUE(statistics.workers.empty());

        first.stop();
        second.stop();
    }

    /**
     * @brief Tests that attach() is refused while a run is in flight, and that detach() then stops
     *        the master and leaves it installed until the run has returned.
     */
    TEST(Medium_DistributedE2ETest, AttachIsRefusedAndDetachDeferredDuringARun)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 128;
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
        ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        const OffloadCoordinator* const installed = master_context.offload();

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "held_during_attach", a, b, out);
        ASSERT_TRUE(graph.compile());
        BackgroundRun run(graph);
        ASSERT_TRUE(worker.wait_for_dispatches(1));

        InProcessFabric second_fabric;
        const std::shared_ptr<InProcessTransport> second_transport =
            InProcessTransport::make_master(second_fabric);
        const Result<Cluster> second = Cluster::attach(master_runtime, second_transport);
        ASSERT_FALSE(second.has_value());
        EXPECT_EQ(second.error().code, ErrorCode::InvalidState);
        EXPECT_TRUE(was_never_started(*second_transport))
            << "the refusal came after a transport start";
        EXPECT_EQ(master_context.offload(), installed);
        EXPECT_EQ(cluster.alive_workers(), 1u) << "the refused attach stopped the installed master";
        EXPECT_EQ(cluster.statistics().pending_tasks, 1u);

        cluster.detach();
        EXPECT_EQ(master_context.offload(), installed)
            << "detach() removed the coordinator the run in flight reads";
        EXPECT_EQ(cluster.alive_workers(), 0u);

        ASSERT_TRUE(run.succeeded(K_WAIT))
            << "the run hung on a node the detached master still held";
        expect_sum(out, a, b);
        EXPECT_EQ(cluster.statistics().redispatched, 1u);

        cluster.detach();
        EXPECT_EQ(master_context.offload(), nullptr)
            << "detach() after the run left the stopped master installed";
    }

    /** @brief Tests that attach refuses a host runtime, which runs no offload. */
    TEST(Small_ClusterAttach, AHostRuntimeIsRefused)
    {
        Runtime host = Runtime::create_host().value();
        InProcessFabric fabric;
        const std::shared_ptr<InProcessTransport> transport =
            InProcessTransport::make_master(fabric);

        const Result<Cluster> attached = Cluster::attach(host, transport);

        ASSERT_FALSE(attached.has_value());
        EXPECT_EQ(attached.error().code, ErrorCode::Unsupported);
        EXPECT_TRUE(was_never_started(*transport))
            << "the transport was started before the refusal";
    }

    /** @brief Tests that a handle that was moved from still names the master it named before. */
    TEST(Medium_DistributedE2ETest, MovedFromHandleStillNamesTheMaster)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        InProcessFabric fabric;
        Cluster source =
            Cluster::attach(master_runtime, InProcessTransport::make_master(fabric)).value();
        Cluster moved = std::move(source);
        Cluster assigned = moved;
        assigned = std::move(moved);

        EXPECT_EQ(source.alive_workers(), 0u);
        EXPECT_EQ(moved.offloaded(), 0u);
        EXPECT_TRUE(assigned.wait_for_workers(0, std::chrono::milliseconds(0)));

        source.detach();

        EXPECT_EQ(master_context.offload(), nullptr) << "the moved-from handle names no master";
        EXPECT_FALSE(moved.wait_for_workers(0, std::chrono::milliseconds(0)))
            << "the handle moved to names another master than its source";
        EXPECT_FALSE(assigned.wait_for_workers(0, std::chrono::milliseconds(0)));
    }

    /**
     * @brief Tests that attach refuses a liveness or handshake timeout of 0 and names it, and
     *        accepts a deadline of 0.
     */
    TEST(Medium_DistributedE2ETest, RefusesATimeoutBelowOneMillisecond)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        // An earlier test may leave its master attached; a refused attach leaves it as it was.
        const OffloadCoordinator* const installed_before = master_context.offload();
        const auto refusal_of = [&master_runtime](ClusterOptions options)
        {
            InProcessFabric refusal_fabric;
            const std::shared_ptr<InProcessTransport> transport =
                InProcessTransport::make_master(refusal_fabric);
            const Result<Cluster> attached =
                Cluster::attach(master_runtime, transport, std::move(options));
            EXPECT_TRUE(was_never_started(*transport))
                << "the transport was started before the refusal";
            return attached.has_value() ? std::string() : attached.error().message;
        };

        ClusterOptions without_liveness;
        without_liveness.liveness_timeout = std::chrono::milliseconds(0);
        const std::string liveness_refusal = refusal_of(std::move(without_liveness));
        EXPECT_NE(liveness_refusal.find("ClusterOptions::liveness_timeout is 0 ms"),
                  std::string::npos)
            << "the error says: " << liveness_refusal;

        ClusterOptions without_registration;
        without_registration.registration_timeout = std::chrono::milliseconds(0);
        const std::string registration_refusal = refusal_of(std::move(without_registration));
        EXPECT_NE(registration_refusal.find("ClusterOptions::registration_timeout is 0 ms"),
                  std::string::npos)
            << "the error says: " << registration_refusal;
        EXPECT_EQ(master_context.offload(), installed_before);

        ClusterOptions without_deadline;
        without_deadline.task_deadline = std::chrono::milliseconds(0);
        without_deadline.liveness_timeout = K_MINIMUM_TIMEOUT;
        without_deadline.registration_timeout = K_MINIMUM_TIMEOUT;
        InProcessFabric fabric;
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          std::move(without_deadline)).value();

        cluster.task_deadline(std::chrono::milliseconds(0));
        cluster.detach();
    }

    /**
     * @brief Tests that Cluster::share stops on a Buffer the runtime places and on such a State.
     */
    TEST(Medium_DistributedE2EDeathTest, ShareStopsOnAPlannedHandle)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        Cluster cluster = Cluster::attach(runtime, InProcessTransport::make_master(fabric)).value();
        auto buffer = runtime.buffer<float>(8, Residency::Planned).value();
        auto field = runtime.state<float>(8, Residency::Planned).value();

        EXPECT_DEATH(static_cast<void>(cluster.share(buffer)),
                     "Cluster::share.buffer.*the handle has Planned residency");
        EXPECT_DEATH(static_cast<void>(cluster.share(std::move(buffer))),
                     "Cluster::share.buffer.*the handle has Planned residency");
        EXPECT_DEATH(static_cast<void>(cluster.share(field)),
                     "Cluster::share.state.*the handle has Planned residency");
        cluster.detach();
    }

    /** @brief Tests that Cluster::share registers the handle of a Buffer and the two of a State. */
    TEST(Medium_DistributedE2ETest, ShareRegistersABufferAndAState)
    {
        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        Cluster cluster = Cluster::attach(runtime, InProcessTransport::make_master(fabric)).value();
        auto buffer = runtime.buffer<float>(8).value();
        auto field = runtime.state<float>(8).value();

        EXPECT_EQ(&cluster.share(buffer), &buffer);
        EXPECT_EQ(&cluster.share(field), &field);

        EXPECT_TRUE(cluster.buffer_handle(buffer.handle()).has_value());
        EXPECT_TRUE(cluster.buffer_handle(field.current_handle()).has_value());
        EXPECT_TRUE(cluster.buffer_handle(field.next_handle()).has_value());
        cluster.detach();
    }

    /** @brief Tests that Cluster::share skips a moved-from handle. */
    TEST(Medium_DistributedE2ETest, ShareSkipsAnEmptyHandle)
    {
        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        Cluster cluster = Cluster::attach(runtime, InProcessTransport::make_master(fabric)).value();
        auto moved_from = runtime.buffer<float>(8).value();
        auto taken = std::move(moved_from);
        ASSERT_EQ(taken.size(), 8u);

        cluster.share(moved_from);

        EXPECT_FALSE(cluster.buffer_handle(taken.handle()).has_value())
            << "a buffer nobody shared has a handle";
        cluster.detach();
    }

    /** @brief Tests that Cluster::share registers a buffer of Host residency. */
    TEST(Medium_DistributedE2ETest, ShareRegistersAHostResidentBuffer)
    {
        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        Cluster cluster = Cluster::attach(runtime, InProcessTransport::make_master(fabric)).value();

        auto pinned =
            cluster.share(runtime.buffer<float>(8, DeviceIndex{0}, Residency::Host).value());

        EXPECT_TRUE(cluster.buffer_handle(pinned.handle()).has_value());
        cluster.detach();
    }

    /** @brief Tests that a worker agent seals the registry it is built with, before start(). */
    TEST(Medium_DistributedE2ETest, WorkerAgentSealsItsRegistry)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        std::atomic<int> worker_runs{0};
        InProcessFabric fabric;
        const sushi_ptr<KernelRegistry> kernels = vec_add_kernels(worker_runs);
        ASSERT_FALSE(kernels->is_sealed());

        LocalWorker worker(InProcessTransport::make_worker(fabric), kernels);

        EXPECT_TRUE(kernels->is_sealed()) << "the agent read its operations from an open registry";
    }
} // namespace
