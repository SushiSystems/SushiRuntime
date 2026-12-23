/**************************************************************************/
/* test_offload.cpp                                                       */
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
 * @file test_offload.cpp
 * @brief Tests what a run leaves behind when its tasks go to workers and come back.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/machine/node_label.hpp>
#include <SushiRuntime/machine/operating_system.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/graph/run_batch.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/device_probe/device_probe.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/cluster_load/in_memory_offload_policy.hpp>
#include <SushiRuntime/scripted_worker/scripted_frames.hpp>
#include <SushiRuntime/scripted_worker/scripted_worker.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/registered_task.hpp>
#include <SushiRuntime/distributed/tcp_transport.hpp>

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
    /** @brief Names the State-step operation: next[i] = cur[i] + (i % 7). */
    constexpr auto K_STATE_STEP = "state.step"_op;

    /**
     * @brief Returns a registry that holds the State-step kernel.
     * @param runs Counts the kernel's runs; outlives the registry.
     */
    sushi_ptr<KernelRegistry> state_step_kernels(std::atomic<int>& runs)
    {
        sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
        kernels->register_host_kernel(
            K_STATE_STEP,
            [&runs](span<const BufferView> inputs, span<const BufferView> outputs,
                    const NodeOptions&)
            {
                const int* current = inputs[0].as<const int>();
                int* next = outputs[0].as<int>();
                const std::size_t count = outputs[0].size_bytes / sizeof(int);

                for (std::size_t index = 0; index < count; ++index)
                    next[index] = current[index] + static_cast<int>(index % 7);
                runs.fetch_add(1, std::memory_order_relaxed);
            });
        return kernels;
    }

    /** @brief Records @p writes local fills of @p buffer, the n-th with base 10 * n. */
    void add_local_writes(Graph& graph, const USMFloats& buffer, int writes)
    {
        for (int write = 1; write <= writes; ++write)
            add_local_fill(graph, "write", buffer, 10.0f * static_cast<float>(write));
    }

    /** @brief Runs a graph for a number of steps and returns once they have ended. */
    using StepRun = std::function<void(Graph& graph, std::size_t steps)>;

    /** @brief Runs the steps as one replayed run. */
    void run_steps(Graph& graph, std::size_t steps)
    {
        graph.run(steps).value();
    }

    /** @brief Runs the steps as the one entry of a batch. */
    void run_as_batch(Graph& graph, std::size_t steps)
    {
        BatchRunHandle handle = RunBatch().add(graph, steps).run_async().value();
        handle.wait().value();
    }

    /**
     * @brief Evolves a distributed State<int> for @p steps steps on a cluster with one
     *        worker and returns its final field.
     * @param offloaded Receives the master's count of offloaded dispatches.
     */
    std::vector<int> evolve_distributed_state(std::size_t count, std::size_t steps,
                                              std::uint64_t& offloaded,
                                              const StepRun& run = run_steps)
    {
        std::atomic<int> runs{0};
        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        LocalWorker worker(InProcessTransport::make_worker(fabric), state_step_kernels(runs));

        Cluster cluster =
            Cluster::attach(runtime, InProcessTransport::make_master(fabric), eager_options())
                .value();
        EXPECT_TRUE(worker.start());
        if (!cluster.wait_for_workers(1, K_WAIT))
            throw std::runtime_error("the worker did not register with the cluster");

        auto field = cluster.share(runtime.state<int>(count).value());
        for (std::size_t index = 0; index < count; ++index)
        {
            field.current()[index] = static_cast<int>(index);
            field.next()[index] = static_cast<int>(index);
        }

        const std::uint64_t parameters[] = {static_cast<std::uint64_t>(count)};
        NodeOptions step;
        step.operation = K_STATE_STEP;
        step.parameters = parameters;

        auto graph = runtime.graph();
        graph.add_rule(field,
                       [](std::size_t index, const int* current, int* next)
                       { next[index] = current[index] + static_cast<int>(index % 7); },
                       step);
        run(graph, steps);

        std::vector<int> result(count);
        for (std::size_t index = 0; index < count; ++index)
            result[index] = field[index];

        offloaded = cluster.offloaded();
        worker.stop();
        return result;
    }

    /** @brief Holds what one run of the registered vector-add left behind. */
    struct RegisteredSum
    {
        std::vector<float> values;   /**< The output buffer after the run. */
        int local_runs = 0;          /**< Runs of the master's own kernel. */
        int worker_runs = 0;         /**< Runs of the worker's kernel. */
        std::uint64_t offloaded = 0; /**< Dispatches the master sent to a worker. */
    };

    /**
     * @brief Runs out = a + b as a task recorded by record_registered_task(), with no lambda.
     * @param with_worker Attaches a cluster with one worker and shares the buffers.
     */
    RegisteredSum run_registered_sum(std::size_t count, bool with_worker)
    {
        std::atomic<int> local_runs{0};
        std::atomic<int> worker_runs{0};

        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, count, 0.0f);
        USMFloats b(queue, count, 0.0f);
        USMFloats out(queue, count, K_UNWRITTEN);
        a.ramp(1.0f);
        b.ramp(2.0f);

        InProcessFabric fabric;
        std::optional<LocalWorker> worker;
        std::optional<Cluster> cluster;
        if (with_worker)
        {
            worker.emplace(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
            cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                      eager_options()).value();
            EXPECT_TRUE(worker->start());
            EXPECT_TRUE(cluster->wait_for_workers(1, K_WAIT));
            share(*cluster, a);
            share(*cluster, b);
            share(*cluster, out);
        }

        const sushi_ptr<KernelRegistry> kernels = vec_add_kernels(local_runs);
        NodeOptions options;
        options.name = "registered_sum";
        options.operation = K_VEC_ADD;
        const TaskBuffer inputs[] = {{a.view(), a.handle()}, {b.view(), b.handle()}};
        const TaskBuffer outputs[] = {{out.view(), out.handle()}};

        auto graph = master_runtime.graph();
        graph.extend([&](Recorder& recorder)
        {
            record_registered_task(recorder, *kernels, options,
                                   span<const TaskBuffer>(inputs, 2),
                                   span<const TaskBuffer>(outputs, 1));
        });
        graph.run().value();

        RegisteredSum sum;
        sum.values.assign(out.data(), out.data() + out.count());
        sum.local_runs = local_runs.load(std::memory_order_relaxed);
        sum.worker_runs = worker_runs.load(std::memory_order_relaxed);
        sum.offloaded = cluster.has_value() ? cluster->offloaded() : 0;
        if (worker.has_value())
            worker->stop();
        return sum;
    }

    /**
     * @brief Tests that retiring a shared buffer's handle unshares it and that the
     *        BUFFER_RELEASE the master sends empties the worker's cache.
     */
    TEST(Medium_DistributedE2ETest, ARetiredHandleIsUnsharedAndReleasedOnTheWorker)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 256;
        std::atomic<int> worker_runs{0};
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);

        InProcessFabric fabric;
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        GlobalHandle retired = GlobalHandle::null();
        std::uint64_t evictions_before = 0;
        {
            USMFloats a(queue, K_COUNT, 1.0f);
            USMFloats b(queue, K_COUNT, 2.0f);
            USMFloats out(queue, K_COUNT, K_UNWRITTEN);
            share(cluster, a);
            share(cluster, b);
            share(cluster, out);
            {
                auto graph = master_runtime.graph();
                add_vec_add(graph, "vec_add", a, b, out);
                graph.run().value();
            }
            ASSERT_EQ(worker_runs.load(), 1)
                << "the task ran on the local fallback, not on the worker";
            ASSERT_GT(worker.statistics().cache_bytes, 0u);
            ASSERT_TRUE(cluster.buffer_handle(a.handle()).has_value());
            retired = a.handle();
            evictions_before = worker.statistics().cache_evictions;
        }

        EXPECT_FALSE(cluster.buffer_handle(retired).has_value());
        EXPECT_TRUE(eventually([&] { return worker.statistics().cache_bytes == 0; }))
            << "no BUFFER_RELEASE emptied the worker's cache";
        EXPECT_GT(worker.statistics().cache_evictions, evictions_before);

        worker.stop();
    }

    /** @brief Tests that inputs reach a worker, its kernel runs there and the output returns. */
    TEST(Medium_DistributedE2ETest, OffloadVectorAddRoundTrip)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 1024;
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
        EXPECT_TRUE(cluster.supports(K_VEC_ADD));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "vec_add", a, b, out);
        graph.run().value();

        EXPECT_EQ(worker_runs.load(), 1) << "the task ran on the local fallback, not on the worker";
        EXPECT_EQ(cluster.offloaded(), 1u);
        expect_sum(out, a, b);

        worker.stop();
    }

    /** @brief Tests that two independent tasks both run on the workers of a two-worker cluster. */
    TEST(Medium_DistributedE2ETest, FanOutAcrossTwoWorkers)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 256;
        std::atomic<int> first_runs{0};
        std::atomic<int> second_runs{0};
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats in(queue, K_COUNT, 0.0f);
        USMFloats first_out(queue, K_COUNT, K_UNWRITTEN);
        USMFloats second_out(queue, K_COUNT, K_UNWRITTEN);
        in.ramp(1.0f);

        InProcessFabric fabric;
        LocalWorker first(InProcessTransport::make_worker(fabric), vec_add_kernels(first_runs));
        LocalWorker second(InProcessTransport::make_worker(fabric), vec_add_kernels(second_runs));
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(first.start());
        ASSERT_TRUE(second.start());
        ASSERT_TRUE(cluster.wait_for_workers(2, K_WAIT));
        EXPECT_EQ(cluster.alive_workers(), 2u);

        share(cluster, in);
        share(cluster, first_out);
        share(cluster, second_out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "fan_out_first", in, in, first_out);
        add_vec_add(graph, "fan_out_second", in, in, second_out);
        graph.run().value();

        EXPECT_EQ(cluster.offloaded(), 2u);
        EXPECT_EQ(first_runs.load() + second_runs.load(), 2);
        expect_sum(first_out, in, in);
        expect_sum(second_out, in, in);

        first.stop();
        second.stop();
    }

    /** @brief Runs one row of local writes before the dispatch on the program's one runtime. */
    class Medium_DistributedE2EVersionTest : public TestSupport::RuntimeTest,
                                             public ::testing::WithParamInterface<int>
    {
    };

    /**
     * @brief Tests that local writes raise a shared buffer's version once each, and that a worker
     *        holding the old version pulls the new one once, whatever the number of writes.
     */
    TEST_P(Medium_DistributedE2EVersionTest, LocalWritesRaiseTheVersionAndCostOnePull)
    {
        const int writes = GetParam();
        constexpr std::size_t K_COUNT = 512;
        std::atomic<int> worker_runs{0};
        Runtime& master_runtime = runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats x(queue, K_COUNT, 1.0f);
        USMFloats y(queue, K_COUNT, K_UNWRITTEN);

        InProcessFabric fabric;
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        Cluster cluster = Cluster::attach(master_runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        share(cluster, x);
        share(cluster, y);

        auto first = master_runtime.graph();
        add_vec_add(first, "first_read", x, x, y);
        first.run().value();
        ASSERT_EQ(worker_runs.load(), 1);
        const std::uint64_t pull_chunks = cluster.statistics().chunks_sent;
        ASSERT_GT(pull_chunks, 0u) << "the worker did not pull the first version";
        const std::optional<BufferHandle> held = cluster.buffer_handle(x.handle());
        ASSERT_TRUE(held.has_value());

        auto second = master_runtime.graph();
        const float last_base = 10.0f * static_cast<float>(writes);
        add_local_writes(second, x, writes);
        add_vec_add(second, "second_read", x, x, y);
        second.run().value();

        const std::optional<BufferHandle> current = cluster.buffer_handle(x.handle());
        ASSERT_TRUE(current.has_value());
        EXPECT_EQ(current->version, held->version + static_cast<std::uint64_t>(writes))
            << "each local write raises the version";
        EXPECT_EQ(worker_runs.load(), 2);
        EXPECT_EQ(cluster.statistics().chunks_sent, 2 * pull_chunks)
            << "the worker pulled the buffer once for all the writes";
        expect_elements(y.data(), y.count(),
                        [last_base](std::size_t index)
                        {
                            return 2.0f * (last_base + static_cast<float>(index));
                        });

        worker.stop();
    }

    INSTANTIATE_TEST_SUITE_P(LocalWrites, Medium_DistributedE2EVersionTest,
                             ::testing::Values(1, 2));

    /** @brief Tests the vector-add offload over TCP on the loopback address. */
    TEST(Medium_DistributedE2ETest, OffloadOverTCPLoopback)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 1024;
        std::atomic<int> worker_runs{0};
        Runtime& master_runtime = TestSupport::RuntimeEnvironment::runtime();
        RuntimeContext& master_context =
            SushiRuntime::Internal::ContextAccess::context(master_runtime);
        sycl::queue& queue = master_context.devices().queue(0);
        USMFloats a(queue, K_COUNT, 0.0f);
        USMFloats b(queue, K_COUNT, 0.0f);
        USMFloats out(queue, K_COUNT, K_UNWRITTEN);
        a.ramp(1.0f);
        b.ramp(3.0f);

        // The default options bind 127.0.0.1 on a port the OS picks, known once attach() returns.
        const std::shared_ptr<TCPTransport> master_transport =
            TCPTransport::make_master(TCPMasterOptions());
        Cluster cluster =
            Cluster::attach(master_runtime, master_transport, eager_options()).value();
        const Endpoint listening = master_transport->local_endpoint();
        ASSERT_NE(listening.port, 0);

        LocalWorker worker(TCPTransport::make_worker(listening), vec_add_kernels(worker_runs));
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        share(cluster, a);
        share(cluster, b);
        share(cluster, out);

        auto graph = master_runtime.graph();
        add_vec_add(graph, "vec_add_tcp", a, b, out);
        graph.run().value();

        EXPECT_EQ(worker_runs.load(), 1);
        expect_sum(out, a, b);
        const ClusterStatistics statistics = cluster.statistics();
        EXPECT_GT(statistics.bytes_sent, 2 * a.size_bytes());
        EXPECT_GT(statistics.bytes_received, out.size_bytes());

        worker.stop();
    }

    /** @brief Tests that a policy reads a worker's facts, and the new ones after a reconnect. */
    TEST(Medium_DistributedE2ETest, PolicySeesWorkerFactsAcrossReconnect)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 16;
        constexpr std::uint64_t K_GPU_MEMORY = 8ull << 30;
        constexpr std::uint64_t K_CPU_MEMORY = 32ull << 30;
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

        const auto facts_with_zone = [&](const char* zone)
        {
            NodeFacts facts;
            facts.name = "rack-7-gpu";
            facts.operating_system = OperatingSystem::Linux;
            facts.labels = {NodeLabel{"zone", zone}, NodeLabel{"tier", "fast"}};
            facts.devices = {DeviceFacts{DeviceKind::GPU, "Test GPU", K_GPU_MEMORY},
                             DeviceFacts{DeviceKind::CPU, "Test CPU", K_CPU_MEMORY}};
            return facts;
        };

        const auto offload_once = [&](ScriptedWorker& worker, const char* node_name)
        {
            auto graph = master_runtime.graph();
            add_vec_add(graph, node_name, a, b, out);
            ASSERT_TRUE(graph.compile());
            BackgroundRun run(graph);
            ASSERT_TRUE(worker.wait_for_dispatches(1));
            ASSERT_EQ(worker.send_stream(whole_result(worker.dispatch(0))), SendStatus::Queued);
            ASSERT_TRUE(run.succeeded(K_WAIT))
                << "execute() did not return after the result of the worker";
        };

        const auto expect_listed_facts = [&](const char* zone)
        {
            const std::vector<WorkerSnapshot> workers = cluster.statistics().workers;
            ASSERT_EQ(workers.size(), 1u);
            const NodeFacts& facts = workers[0].facts;
            EXPECT_EQ(facts.name, "rack-7-gpu");
            EXPECT_EQ(facts.operating_system, OperatingSystem::Linux);
            ASSERT_EQ(facts.labels.size(), 2u);
            EXPECT_EQ(facts.labels[0].key, "zone");
            EXPECT_EQ(facts.labels[0].value, zone);
            EXPECT_EQ(facts.labels[1].key, "tier");
            EXPECT_EQ(facts.labels[1].value, "fast");
            ASSERT_EQ(facts.devices.size(), 2u);
            EXPECT_EQ(facts.devices[0].kind, DeviceKind::GPU);
            EXPECT_EQ(facts.devices[0].name, "Test GPU");
            EXPECT_EQ(facts.devices[0].memory_bytes, K_GPU_MEMORY);
            EXPECT_EQ(facts.devices[1].kind, DeviceKind::CPU);
            EXPECT_EQ(facts.devices[1].memory_bytes, K_CPU_MEMORY);
        };

        {
            ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
            worker.report(facts_with_zone("a"));
            ASSERT_TRUE(worker.start());
            ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
            share(cluster, a);
            share(cluster, b);
            share(cluster, out);
            offload_once(worker, "before_reconnect");
            expect_listed_facts("a");
        }
        ASSERT_TRUE(eventually([&] { return cluster.alive_workers() == 0; }))
            << "the master kept the worker after it left";

        {
            ScriptedWorker worker(fabric, K_VEC_ADD, DispatchAnswer::Accept);
            worker.report(facts_with_zone("b"));
            ASSERT_TRUE(worker.start());
            ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
            offload_once(worker, "after_reconnect");
            expect_listed_facts("b");
        }

        EXPECT_EQ(policy->calls(), 2);
    }

    /** @brief Tests that the fluent surface builds and runs an offloaded task. */
    TEST(Medium_DistributedE2ETest, FluentClusterOffload)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 1024;
        std::atomic<int> worker_runs{0};
        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        Cluster cluster =
            Cluster::attach(runtime, InProcessTransport::make_master(fabric), eager_options())
                .value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));

        auto a = cluster.share(runtime.buffer<float>(K_COUNT).value());
        auto b = cluster.share(runtime.buffer<float>(K_COUNT).value());
        auto out = cluster.share(runtime.buffer<float>(K_COUNT).value());
        for (std::size_t index = 0; index < K_COUNT; ++index)
        {
            a[index] = static_cast<float>(index);
            b[index] = static_cast<float>(2 * index);
            out[index] = K_UNWRITTEN;
        }

        const float* left = a.data();
        const float* right = b.data();
        float* sum = out.data();
        const std::uint64_t parameters[] = {static_cast<std::uint64_t>(K_COUNT)};
        NodeOptions vector_add;
        vector_add.operation = K_VEC_ADD;
        vector_add.parameters = parameters;

        auto graph = runtime.graph();
        graph.add(K_COUNT, Reads(a, b), Writes(out),
                  [left, right, sum](std::size_t index)
                  {
                      sum[index] = left[index] + right[index];
                  },
                  vector_add);
        graph.run().value();

        EXPECT_GE(cluster.offloaded(), 1u);
        EXPECT_GE(worker_runs.load(), 1);
        expect_elements(sum, K_COUNT,
                        [left, right](std::size_t index) { return left[index] + right[index]; });

        worker.stop();
    }

    /** @brief Tests offload of a double-buffered State across even and odd step counts. */
    TEST(Medium_DistributedE2ETest, FluentDistributedStateParity)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 1024;
        constexpr std::size_t K_EVEN_STEPS = 4;
        constexpr std::size_t K_ODD_STEPS = 5;
        std::uint64_t offloaded_even = 0;
        std::uint64_t offloaded_odd = 0;
        const std::vector<int> even =
            evolve_distributed_state(K_COUNT, K_EVEN_STEPS, offloaded_even);
        const std::vector<int> odd = evolve_distributed_state(K_COUNT, K_ODD_STEPS, offloaded_odd);

        EXPECT_GE(offloaded_even, 1u);
        EXPECT_GE(offloaded_odd, 1u);
        expect_elements(even.data(), even.size(), [](std::size_t index)
        {
            return static_cast<int>(index + K_EVEN_STEPS * (index % 7));
        });
        expect_elements(odd.data(), odd.size(), [](std::size_t index)
        {
            return static_cast<int>(index + K_ODD_STEPS * (index % 7));
        });
    }

    /** @brief Tests that a batch waits for the node of a step to return from the worker. */
    TEST(Medium_DistributedE2ETest, Regression_ABatchWaitsForTheNodeAStepHasOut)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 1024;
        constexpr std::size_t K_STEPS = 5;
        std::uint64_t offloaded = 0;

        const std::vector<int> field =
            evolve_distributed_state(K_COUNT, K_STEPS, offloaded, run_as_batch);

        EXPECT_GE(offloaded, 1u);
        expect_elements(field.data(), field.size(), [](std::size_t index)
        {
            return static_cast<int>(index + K_STEPS * (index % 7));
        });
    }

    /** @brief Tests that each local step of a State bumps the buffer that step wrote. */
    TEST(Medium_DistributedE2ETest, DynamicStateBumpsTheLiveBufferAfterSwap)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 64;
        constexpr std::size_t K_STEPS = 2;
        InProcessFabric fabric;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        Cluster cluster = Cluster::attach(runtime, InProcessTransport::make_master(fabric)).value();

        auto field = cluster.share(runtime.state<int>(K_COUNT).value());
        for (std::size_t index = 0; index < K_COUNT; ++index)
        {
            field.current()[index] = static_cast<int>(index);
            field.next()[index] = static_cast<int>(index);
        }

        const GlobalHandle front = field.current_handle();
        const GlobalHandle back = field.next_handle();
        const std::optional<BufferHandle> front_before = cluster.buffer_handle(front);
        const std::optional<BufferHandle> back_before = cluster.buffer_handle(back);
        ASSERT_TRUE(front_before.has_value());
        ASSERT_TRUE(back_before.has_value());

        // No worker is attached, so both steps run here: the first writes back, the second front.
        const std::uint64_t parameters[] = {static_cast<std::uint64_t>(K_COUNT)};
        NodeOptions step;
        step.operation = K_STATE_STEP;
        step.parameters = parameters;

        auto graph = runtime.graph();
        graph.add_rule(field,
                       [](std::size_t index, const int* current, int* next)
                       { next[index] = current[index] + static_cast<int>(index % 7); },
                       step);
        graph.run(K_STEPS).value();

        const std::optional<BufferHandle> front_after = cluster.buffer_handle(front);
        const std::optional<BufferHandle> back_after = cluster.buffer_handle(back);
        ASSERT_TRUE(front_after.has_value());
        ASSERT_TRUE(back_after.has_value());
        EXPECT_GT(front_after->version, front_before->version)
            << "the step after the swap did not bump the buffer it wrote";
        EXPECT_GT(back_after->version, back_before->version);
        EXPECT_EQ(front_after->version - front_before->version,
                  back_after->version - back_before->version)
            << "two steps wrote each buffer once, so both versions rise by the same amount";

        EXPECT_EQ(cluster.offloaded(), 0u);
        for (std::size_t index = 0; index < K_COUNT; ++index)
            ASSERT_EQ(field[index], static_cast<int>(index + K_STEPS * (index % 7)));
    }

    /** @brief Tests that a task with no lambda gives one result with a worker and with none. */
    TEST(Medium_DistributedE2ETest, RegisteredTaskRunsWithAndWithoutAWorker)
    {
        if (!SushiRuntime::Test::has_any_sycl_device())
            GTEST_SKIP() << "SYCL reports no device.";

        constexpr std::size_t K_COUNT = 512;
        const RegisteredSum local = run_registered_sum(K_COUNT, false);
        const RegisteredSum remote = run_registered_sum(K_COUNT, true);

        EXPECT_EQ(local.local_runs, 1);
        EXPECT_EQ(local.worker_runs, 0);
        EXPECT_EQ(remote.local_runs, 0) << "the registered kernel ran locally beside a worker";
        EXPECT_EQ(remote.worker_runs, 1);
        EXPECT_EQ(remote.offloaded, 1u);

        ASSERT_EQ(local.values.size(), K_COUNT);
        ASSERT_EQ(remote.values.size(), K_COUNT);
        expect_elements(local.values.data(), K_COUNT,
                        [](std::size_t index) { return 3.0f * static_cast<float>(index); });
        expect_elements(remote.values.data(), K_COUNT,
                        [&local](std::size_t index) { return local.values[index]; });
    }

    /**
     * @brief Tests that Device buffers reach a worker and its output returns, with no host access
     *        to them.
     *
     * The master drives the CPU device and keeps Device memory on guarded pages, so a host access
     * outside a kernel or a runtime copy ends the process.
     */
    TEST(Medium_DistributedE2ETest, DeviceBuffersReachAWorkerAndItsOutputReturns)
    {
        constexpr std::size_t K_COUNT = 1024;
        std::atomic<int> worker_runs{0};
        InProcessFabric fabric;
        RuntimeConfig config;
        config.devices.include_gpu = false;
        config.devices.include_accelerator = false;
        config.guard_device_memory = true;
        Result<Runtime> guarded = Runtime::create(config);
        if (!guarded.has_value())
            GTEST_SKIP() << "No SYCL CPU device: " << guarded.error().message;
        Runtime& runtime = guarded.value();
        LocalWorker worker(InProcessTransport::make_worker(fabric), vec_add_kernels(worker_runs));
        Cluster cluster = Cluster::attach(runtime, InProcessTransport::make_master(fabric),
                                          eager_options()).value();
        ASSERT_TRUE(worker.start());
        ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
        const auto device_floats = [&]()
        {
            return cluster.share(
                runtime.buffer<float>(K_COUNT, DeviceIndex{0}, Residency::Device).value());
        };
        auto a = device_floats();
        auto b = device_floats();
        auto out = device_floats();
        ASSERT_TRUE(a.write_range({0, K_COUNT}, std::vector<float>(K_COUNT, 2.5f)).has_value());
        ASSERT_TRUE(b.write_range({0, K_COUNT}, std::vector<float>(K_COUNT, 4.0f)).has_value());
        NodeOptions vector_add;
        vector_add.operation = K_VEC_ADD;
        auto graph = runtime.graph();
        graph.add(K_COUNT, In(a), In(b), Out(out),
                  [](std::size_t index, const float* left, const float* right, float* sum)
                  { sum[index] = left[index] + right[index]; },
                  vector_add);

        ASSERT_TRUE(graph.run().has_value());

        EXPECT_EQ(worker_runs.load(), 1) << "the task ran on the local fallback, not on the worker";
        EXPECT_EQ(cluster.offloaded(), 1u);
        EXPECT_EQ(out.read_range({0, K_COUNT}).value(), std::vector<float>(K_COUNT, 6.5f));

        worker.stop();
    }
} // namespace
