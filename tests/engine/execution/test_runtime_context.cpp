/**************************************************************************/
/* test_runtime_context.cpp                                               */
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
 * @file test_runtime_context.cpp
 * @brief Tests the RuntimeContext: its profiling queues, its topology, its shutdown order and its device guard.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdlib>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <numeric>
#include <string>
#include <tuple>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiProfiler/clock/manual_tick_source.hpp>
#include <SushiProfiler/collector/collector.hpp>
#include <SushiProfiler/collector/collector_settings.hpp>
#include <SushiProfiler/collector/drain_batch.hpp>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/seeded_executor.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/device/queue_flavour.hpp>
#include <SushiRuntime/device_profile/device_profile_file.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/machine/device_filter.hpp>
#include <SushiRuntime/memory/handle_ports.hpp>
#include <SushiRuntime/memory/usm_request.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/partitioning/split_objective.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/recording_observer.hpp>
#include <SushiRuntime/report/run_observer.hpp>
#include <SushiRuntime/runtime_assembly/context_factory.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_coordinator.hpp>
#include <SushiRuntime/task/offload_sink.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/topology/hw_discovery.hpp>
#include <SushiRuntime/topology/hwloc_numa_reader.hpp>
#include <SushiRuntime/topology/in_memory_topology_provider.hpp>
#include <SushiRuntime/topology/matrix_distance_model.hpp>
#include <SushiRuntime/topology/numa_mapper.hpp>
#include <SushiRuntime/topology/sycl_device_enumerator.hpp>
#include <SushiRuntime/topology/sycl_kernel_support.hpp>
#include <SushiRuntime/transfer/transfer_path.hpp>
#include <SushiRuntime/usm_guard/usm_shared.hpp>

#include "support/context_environment.hpp"
#include "support/host_context.hpp"
#include "support/host_runtime.hpp"

using namespace SushiRuntime;

/** @brief Tests the profiling queue RuntimeContext::devices() builds against the plain queue. */
namespace ProfilingQueueTests
{
    using namespace SushiRuntime::Internal::Execution;
    using SushiRuntime::Test::USMShared;

    namespace
    {
        /** @brief Names the out-of-order profiling queue of a device. */
        constexpr Internal::Device::QueueFlavour K_PROFILING_FLAVOUR{false, true};

    } // namespace

    /**
     * @brief Tests that the profiling queue carries enable_profiling and shares the plain queue's
     *        context.
     */
    TEST(Medium_ProfilingQueue, ProfilingQueueAddsThePropertyAndSharesTheContext)
    {
        RuntimeContext& context = TestSupport::ContextEnvironment::context();

        sycl::queue& plain = context.devices().queue(0);
        EXPECT_FALSE(plain.has_property<sycl::property::queue::enable_profiling>())
            << "the plain queue must be unchanged from today's non-profiling shape";

        sycl::queue& profiling = context.devices().queue(0, K_PROFILING_FLAVOUR);
        EXPECT_TRUE(profiling.has_property<sycl::property::queue::enable_profiling>());
        EXPECT_EQ(profiling.get_context(), plain.get_context())
            << "the two queues must share one context so USM stays legal on either";
    }

    /** @brief Tests that the profiling flavour is a queue of its own, apart from the plain one. */
    TEST(Medium_ProfilingQueue, TheProfilingFlavourIsNotThePlainQueue)
    {
        RuntimeContext& context = TestSupport::ContextEnvironment::context();

        EXPECT_FALSE(context.devices().queue(0) == context.devices().queue(0, K_PROFILING_FLAVOUR))
            << "a plain queue records no timestamps, so the profiling flavour cannot alias it";
    }

    /**
     * @brief Tests that a kernel on the profiling queue dereferences USM allocated through the plain
     *        queue.
     */
    TEST(Medium_ProfilingQueue, USMFromThePlainQueueIsUsableOnTheProfilingQueue)
    {
        constexpr std::size_t N = 256;

        RuntimeContext& context = TestSupport::ContextEnvironment::context();
        sycl::queue& plain = context.devices().queue(0);
        sycl::queue& profiling = context.devices().queue(0, K_PROFILING_FLAVOUR);

        USMShared<int> usm(plain, N);
        ASSERT_TRUE(usm);
        int* data = usm.get();
        std::iota(data, data + N, 0);
        std::vector<int> doubled(N);
        std::iota(doubled.begin(), doubled.end(), 0);
        std::transform(doubled.begin(), doubled.end(), doubled.begin(), [](int value) { return value * 2; });

        profiling.submit([&](sycl::handler& h)
        {
            h.parallel_for(sycl::range<1>(N), [=](sycl::id<1> idx)
            {
                data[idx] = data[idx] * 2;
            });
        }).wait_and_throw();

        EXPECT_EQ(std::vector<int>(data, data + N), doubled)
            << "the profiling queue's kernel did not double every element";
    }
} // namespace ProfilingQueueTests

/** @brief Tests hardware discovery, NUMA distances and the invalid-NUMA fallbacks. */
namespace TopologyTests
{
    using namespace SushiRuntime::Internal::Execution;
    using namespace SushiRuntime::Internal::Topology;

    namespace
    {
        /** @brief Holds the number of USM kinds the aligned allocation tests cover. */
        constexpr std::size_t K_ALIGNED_KIND_COUNT = 3;

        /** @brief Lists the USM kinds the aligned allocation tests cover: shared, device, host. */
        const std::array<Internal::Memory::USMKind, K_ALIGNED_KIND_COUNT> K_ALIGNED_KINDS = {
            Internal::Memory::USMKind::Shared,
            Internal::Memory::USMKind::Device,
            Internal::Memory::USMKind::Host,
        };

        /**
         * @brief Returns whether the toolchain's aligned shared allocation honours @p alignment.
         *
         * Several allocations are live at once, so a heap that happens to hand out one aligned
         * address does not pass the probe.
         */
        bool shared_allocation_honours(sycl::queue& queue, std::size_t alignment)
        {
            constexpr std::size_t K_PROBES = 8;
            std::array<void*, K_PROBES> probes{};
            bool honoured = true;
            for (void*& probe : probes)
            {
                probe = sycl::aligned_alloc_shared(alignment, 1, queue);
                honoured = honoured && probe != nullptr
                           && reinterpret_cast<std::uintptr_t>(probe) % alignment == 0u;
            }
            for (void* const probe : probes)
                sycl::free(probe, queue);
            return honoured;
        }

        /** @brief Hands the tests of the allocator that run on a device the program's one context. */
        class ContextFixture : public ::testing::Test
        {
            protected:
                /** @brief Returns the context. */
                RuntimeContext& context() { return TestSupport::ContextEnvironment::context(); }
        };

        /** @brief Holds a host context for the tests of the allocator that need no device. */
        class HostContextFixture : public ::testing::Test
        {
            protected:
                /** @brief Builds the host context. */
                void SetUp() override
                {
                    context_owner_ = TestSupport::make_host_context();
                }

                /** @brief Returns the context. */
                RuntimeContext& context() { return *context_owner_; }

            private:
                std::shared_ptr<RuntimeContext> context_owner_; /**< The context of the test. */
        };

        /** @brief Names a USM kind and an alignment in the byte count, for the parameter tables. */
        using AlignedRequest = std::tuple<Internal::Memory::USMKind, std::size_t, std::size_t>;
    } // namespace

    /** @brief Fixture of the tests that run a queue for an id no node has. */
    class Medium_InvalidNUMAQueue : public ContextFixture, public ::testing::WithParamInterface<int>
    {
    };

    /** @brief Tests that a queue for an id no node has runs a host task. */
    TEST_P(Medium_InvalidNUMAQueue, RunsAHostTask)
    {
        std::atomic<bool> ran{false};

        sycl::queue& fallback_queue = context().devices().queue_or_numa_local(std::nullopt, GetParam());
        fallback_queue.submit([&ran](sycl::handler& h)
        {
            SushiRuntime::Detail::enqueue_host_task(h, [&ran]() { ran.store(true); });
        }).wait();

        EXPECT_TRUE(ran.load()) << "the fallback queue did not run the host task";
    }

    INSTANTIATE_TEST_SUITE_P(Rows, Medium_InvalidNUMAQueue, ::testing::Values(999, -5));

    /** @brief Fixture of the tests that allocate on an id no node has. */
    class Small_InvalidNUMAAllocation : public HostContextFixture
    {
    };

    /**
     * @brief Tests that an allocation on an out-of-range NUMA ID falls back to a usable node.
     *
     * A negative id is what a caller gets from a topology that reported no NUMA
     * information, so it has to resolve to something rather than index out of
     * bounds. The allocation lands on a device the allocator holds.
     */
    TEST_F(Small_InvalidNUMAAllocation, AnAllocationOnAnInvalidNUMAFallsBackToAHeldDevice)
    {
        constexpr int INVALID_NUMA_ID = -5;
        const std::size_t device = context().devices().device_for_numa(INVALID_NUMA_ID);

        void* const ptr = context().memory().allocate({Internal::Memory::USMKind::Shared, 128, 0, device});

        ASSERT_NE(ptr, nullptr) << "Fallback allocation returned null.";
        EXPECT_LT(device, context().memory().device_count());
        context().memory().release(ptr, device);
    }

    /** @brief Fixture of the aligned allocation rows: a kind, an alignment and a byte count. */
    class Medium_AlignedAllocation : public ContextFixture, public ::testing::WithParamInterface<AlignedRequest>
    {
        protected:
            /** @brief Skips a shared request on a toolchain that does not honour its alignment. */
            void SetUp() override
            {
                ContextFixture::SetUp();
                if (std::get<0>(GetParam()) == Internal::Memory::USMKind::Shared
                    && !shared_allocation_honours(context().devices().queue(0), std::get<1>(GetParam())))
                    GTEST_SKIP() << "the toolchain's aligned shared allocation ignores alignment "
                                 << std::get<1>(GetParam());
            }
    };

    /** @brief Tests that the address starts on the requested alignment. */
    TEST_P(Medium_AlignedAllocation, StartsOnTheAlignment)
    {
        const auto [kind, alignment, bytes] = GetParam();

        void* const ptr = context().memory().allocate({kind, bytes, alignment, 0});

        ASSERT_NE(ptr, nullptr);
        EXPECT_EQ(reinterpret_cast<std::uintptr_t>(ptr) % alignment, 0u);
        context().memory().release(ptr, 0);
    }

    INSTANTIATE_TEST_SUITE_P(
        Rows, Medium_AlignedAllocation,
        ::testing::Combine(::testing::ValuesIn(K_ALIGNED_KINDS), ::testing::Values(std::size_t{64}, std::size_t{128}),
                           ::testing::Values(std::size_t{1}, std::size_t{100}, std::size_t{4096})));

    /** @brief Fixture of the rows that allocate one aligned block of a kind. */
    class Small_AlignedRecording : public HostContextFixture,
                                   public ::testing::WithParamInterface<Internal::Memory::USMKind>
    {
    };

    /** @brief Tests that the block is released on its device with no error. */
    TEST_P(Small_AlignedRecording, IsReleasedOnItsDeviceWithNoError)
    {
        void* const ptr = context().memory().allocate({GetParam(), 256, 128, 0});
        ASSERT_NE(ptr, nullptr);

        TestRunner::LogCapture capture;
        context().memory().release(ptr, 0);

        EXPECT_EQ(capture.count_at(SushiLog::LogLevel::Error), 0u);
    }

    INSTANTIATE_TEST_SUITE_P(Rows, Small_AlignedRecording, ::testing::ValuesIn(K_ALIGNED_KINDS));

    /** @brief Tests that an aligned allocation on a device index past the last one stops. */
    TEST(Medium_RuntimeContextDeathTest, AnAlignedAllocationOnAMissingDeviceStops)
    {
        RuntimeContext& ctx = TestSupport::ContextEnvironment::context();
        const std::size_t missing_device = ctx.devices().count();

        EXPECT_DEATH(static_cast<void>(ctx.memory().allocate(
                         {Internal::Memory::USMKind::Shared, 64, 128, missing_device})),
                     "USM device index");
        EXPECT_DEATH(static_cast<void>(ctx.memory().allocate(
                         {Internal::Memory::USMKind::Device, 64, 128, missing_device})),
                     "USM device index");
    }
} // namespace TopologyTests

/** @brief Tests that an NVIDIA GPU is discovered through the CUDA backend and mapped to a NUMA node. */
namespace NvidiaTopologyTests
{
    using namespace SushiRuntime::Internal::Execution;
    using namespace SushiRuntime::Internal::Topology;
    using SushiRuntime::Test::USMShared;

    /**
     * @brief Finds any NVIDIA GPU among discovered hardware nodes.
     *
     * Scans the provided list of nodes for a GPU matching NVIDIA-specific keywords like "GeForce", "GTX", or "RTX".
     *
     * @param nodes The vector of discovered hardware nodes.
     * @return A pointer to the matching hardware node, or nullptr if none is found.
     */
    static const HardwareNode* find_nvidia_node(const std::vector<HardwareNode>& nodes)
    {
        for (const auto& n : nodes)
        {
            if (n.is_gpu && n.name.find("NVIDIA") != std::string::npos)
                return &n;
            if (n.is_gpu && (n.name.find("GeForce") != std::string::npos ||
                             n.name.find("GTX")     != std::string::npos ||
                             n.name.find("RTX")     != std::string::npos))
                return &n;
        }
        return nullptr;
    }

    /**
     * @brief Checks if any GPU device is available on a CUDA platform.
     *
     * Queries the SYCL backend for GPU devices and verifies if their platform name contains "CUDA".
     *
     * @return True if a CUDA-backed GPU is available, false otherwise.
     */
    static bool cuda_device_available()
    {
        for (const auto& dev : sycl::device::get_devices(sycl::info::device_type::gpu))
        {
            std::string pname = dev.get_platform().get_info<sycl::info::platform::name>();
            if (pname.find("CUDA") != std::string::npos ||
                pname.find("cuda") != std::string::npos)
                return true;
        }
        return false;
    }

    /**
     * @brief Returns the queue of the first CUDA device of @p context, in the order of the SYCL device list.
     *
     * @return The queue, or nullptr when the context holds no CUDA device.
     */
    static sycl::queue* cuda_queue(RuntimeContext& context)
    {
        auto& queues = context.devices();
        for (std::size_t i = 0; i < queues.count(); ++i)
        {
            const std::string platform =
                queues.queue(i).get_device().get_platform().get_info<sycl::info::platform::name>();
            if (platform.find("CUDA") != std::string::npos)
                return &queues.queue(i);
        }
        return nullptr;
    }

    /** @brief Tells whether the process runs under WSL, which declares itself in WSL_DISTRO_NAME; never true on Windows. */
    static bool running_under_wsl()
    {
#if defined(_WIN32)
        return false;
#else
        return std::getenv("WSL_DISTRO_NAME") != nullptr;
#endif
    }

    /** @brief Fixture of the tests that need a CUDA device; they skip where the machine has none. */
    class Large_RuntimeContextNvidia : public ::testing::Test
    {
        protected:
            /** @brief Skips the test on a machine without a CUDA-capable GPU. */
            void SetUp() override
            {
                if (!cuda_device_available())
                    GTEST_SKIP() << "No CUDA-capable GPU found.";
            }
    };

    /**
     * @brief Verifies that an NVIDIA GPU is discovered when CUDA is active.
     *
     * Probes all devices using HardwareDiscovery and asserts that an NVIDIA GPU is found.
     */
    TEST_F(Large_RuntimeContextNvidia, NvidiaGPUDiscovered)
    {
        SYCLDeviceEnumerator enumerator;
        HwlocNUMAReader reader;
        SYCLKernelSupport kernels;
        HardwareDiscovery discovery(enumerator, reader, kernels);
        DeviceFilter config;
        config.include_cpu = true;
        config.include_gpu = true;

        auto nodes = discovery.probe_all_devices(config).value();
        const HardwareNode* nvidia = find_nvidia_node(nodes);

        ASSERT_NE(nvidia, nullptr) << "NVIDIA GPU not found in discovered hardware nodes.";
        EXPECT_TRUE(nvidia->is_gpu);
        EXPECT_FALSE(nvidia->name.empty());
    }

    /**
     * @brief Verifies that a discovered NVIDIA GPU is assigned a valid NUMA node ID.
     *
     * Maps NUMA distances for the discovered nodes and asserts that the NVIDIA GPU has a valid ID.
     * Under WSL, which gives hwloc no PCI devices, the mapping cannot resolve and the test skips.
     */
    TEST_F(Large_RuntimeContextNvidia, NvidiaGPUHasNUMAMapping)
    {
        if (running_under_wsl())
            GTEST_SKIP() << "WSL gives hwloc no PCI devices, so the GPU maps to the fallback node.";

        SYCLDeviceEnumerator enumerator;
        HwlocNUMAReader reader;
        SYCLKernelSupport kernels;
        HardwareDiscovery discovery(enumerator, reader, kernels);
        DeviceFilter config;
        config.include_gpu = true;
        auto nodes = discovery.probe_all_devices(config).value();
        ASSERT_NE(find_nvidia_node(nodes), nullptr);

        NUMAMapper mapper;
        mapper.map_distances(nodes); // mutates nodes in-place, filling numa_node_id

        const HardwareNode* mapped_nvidia = find_nvidia_node(nodes);
        ASSERT_NE(mapped_nvidia, nullptr);
        EXPECT_GE(mapped_nvidia->numa_node_id, 0) << "The NVIDIA GPU must be assigned to a valid NUMA node.";
    }

    /**
     * @brief Verifies that the RuntimeContext exposes a functional CUDA-backed SYCL queue.
     *
     * Runs a trivial host_task on the CUDA queue and asserts that it ran.
     */
    TEST_F(Large_RuntimeContextNvidia, RuntimeContextExposesNvidiaQueue)
    {
        const auto ctx_owner = SushiRuntime::Test::make_context();
        sycl::queue* const queue = cuda_queue(*ctx_owner);
        ASSERT_NE(queue, nullptr) << "RuntimeContext found no CUDA-backed queue.";
        std::atomic<bool> ran{false};

        queue->submit([&ran](sycl::handler& h)
        {
            SushiRuntime::Detail::enqueue_host_task(h, [&ran] { ran.store(true); });
        }).wait();

        EXPECT_TRUE(ran.load());
    }

    /**
     * @brief Performs an end-to-end vector addition smoke test on an NVIDIA GPU.
     *
     * Allocates USM shared memory, submits a parallel_for kernel on the CUDA queue, and verifies the addition results.
     */
    TEST_F(Large_RuntimeContextNvidia, NvidiaGPUVectorAdd)
    {
        constexpr std::size_t N = 4096;
        const auto ctx_owner = SushiRuntime::Test::make_context();
        sycl::queue* const cuda_q = cuda_queue(*ctx_owner);
        ASSERT_NE(cuda_q, nullptr) << "No CUDA-backed queue in RuntimeContext.";
        USMShared<float> usm_A(*cuda_q, N);
        USMShared<float> usm_B(*cuda_q, N);
        USMShared<float> usm_C(*cuda_q, N);
        ASSERT_TRUE(usm_A);
        ASSERT_TRUE(usm_B);
        ASSERT_TRUE(usm_C);
        float* A = usm_A.get();
        float* B = usm_B.get();
        float* C = usm_C.get();
        std::iota(A, A + N, 0.f);
        std::transform(A, A + N, B, [](float value) { return value * 2.f; });
        std::fill(C, C + N, 0.f);
        std::vector<float> expected(N);
        std::transform(A, A + N, B, expected.begin(), std::plus<float>());

        cuda_q->submit([&](sycl::handler& h)
        {
            h.parallel_for(sycl::range<1>(N), [=](sycl::id<1> idx)
            {
                C[idx] = A[idx] + B[idx];
            });
        }).wait();

        EXPECT_EQ(std::vector<float>(C, C + N), expected) << "The vector addition produced wrong results.";
    }
} // namespace NvidiaTopologyTests

/** @brief Tests the injectable topology provider and NUMA distance model on single-node hardware. */
namespace TopologyAbstractionTests
{
    using namespace SushiRuntime::Internal::Execution;
    using namespace SushiRuntime::Internal::Topology;

    /**
     * @brief Verifies that a GPU node carrying no PCI address is placed on the fallback NUMA node.
     *
     * Builds a node by hand, leaves its PCI address empty and asserts NUMAMapper puts it on node 0.
     */
    TEST(Small_RuntimeContextTopology, GPUWithoutPCIAddressTakesFallbackNUMANode)
    {
        HardwareNode gpu;
        gpu.name = "synthetic GPU without a PCI address";
        gpu.is_gpu = true;

        ASSERT_FALSE(gpu.pci_address.has_value());
        ASSERT_EQ(gpu.numa_node_id, -1);

        std::vector<HardwareNode> nodes{gpu};
        NUMAMapper mapper;
        mapper.map_distances(nodes);

        EXPECT_FALSE(nodes[0].pci_address.has_value());
        EXPECT_EQ(nodes[0].numa_node_id, 0);
    }

    /**
     * @brief Verifies that the context factory forwards an injected provider and distance model.
     *
     * The context reads its core-to-NUMA map from the provider and its distances from the model,
     * so a two-node map and a 10/21 matrix show up unchanged in the context's topology.
     */
    TEST(Small_RuntimeContextTopology, InjectedProviderAndDistanceModelDriveTheContext)
    {
        auto provider = std::make_shared<InMemoryTopologyProvider>(
            std::vector<HardwareNode>{}, std::vector<int>{0, 1});
        auto distance = std::make_shared<MatrixDistanceModel>(
            std::vector<std::vector<int>>{{10, 21}, {21, 10}});

        const auto context = RuntimeContext::create_host(
            1, std::make_shared<SushiRuntime::SeededExecutor>(0),
            std::make_shared<SushiRuntime::ManualClock>(), provider, distance).value();

        EXPECT_EQ(context->topology().numa_distance(0, 0), 10);
        EXPECT_EQ(context->topology().numa_distance(0, 1), 21);
        EXPECT_EQ(context->topology().numa_distance(1, 0), 21);
    }

    /**
     * @brief Verifies that a provider which lists no device makes create() refuse with Unsupported
     *        and a message that names every field of the filter.
     */
    TEST(Small_RuntimeContextTopology, AProviderListingNoDeviceIsRefusedNamingTheFilter)
    {
        auto provider = std::make_shared<InMemoryTopologyProvider>(
            std::vector<HardwareNode>{}, std::vector<int>{0});
        SushiRuntime::DeviceFilter filter;
        filter.include_cpu = false;
        filter.include_gpu = false;
        filter.include_accelerator = false;
        filter.require_fp64 = true;

        const auto refused = RuntimeContext::create(filter, provider);

        ASSERT_FALSE(refused.has_value());
        EXPECT_EQ(refused.error().code, SushiRuntime::ErrorCode::Unsupported);
        const std::string& message = refused.error().message;
        EXPECT_NE(message.find("cpu=no, gpu=no, accelerator=no, require_fp64=yes"),
                  std::string::npos) << message;
    }
} // namespace TopologyAbstractionTests

/** @brief Tests that a context builds its device gate only when the guard is on, and only over CPU devices. */
namespace DeviceGuardTests
{
    using namespace SushiRuntime::Internal::Execution;
    using namespace SushiRuntime::Internal::Topology;

    /** @brief Tests that a host context has a device gate when its guard is on and none when it is off. */
    TEST(Small_RuntimeContextDeviceGuard, AHostContextHasAGateOnlyWhenItsGuardIsOn)
    {
        const auto guarded = TestSupport::make_host_context(nullptr, nullptr, 1, SushiRuntime::DeviceKind::CPU, true);
        const auto plain = TestSupport::make_host_context();

        EXPECT_NE(guarded->device_access_gate(), nullptr);
        EXPECT_EQ(plain->device_access_gate(), nullptr);
    }

    /** @brief Tests that create() refuses the guard with Unsupported over a device that is not a CPU. */
    TEST(Medium_RuntimeContextDeviceGuard, AGuardOverAGPUIsRefusedWithUnsupported)
    {
        HardwareNode gpu;
        gpu.name = "synthetic GPU";
        gpu.is_gpu = true;
        gpu.device_id = 0;
        auto provider = std::make_shared<InMemoryTopologyProvider>(std::vector<HardwareNode>{gpu},
                                                                   std::vector<int>{0});
        RuntimeSettings settings;
        settings.guard_device_memory = true;

        const auto refused = RuntimeContext::create({}, provider, nullptr, settings);

        ASSERT_FALSE(refused.has_value());
        EXPECT_EQ(refused.error().code, SushiRuntime::ErrorCode::Unsupported);
        EXPECT_NE(refused.error().message.find("guard_device_memory"), std::string::npos) << refused.error().message;
    }
} // namespace DeviceGuardTests

/** @brief Tests that RuntimeContext::shutdown() stops the offload coordinator before the pool. */
namespace OffloadSeamShutdownTests
{
    namespace
    {
        using SushiRuntime::make_sushi;
        using SushiRuntime::sushi_ptr;
        using SushiRuntime::Internal::Graph::Node;

        /** @brief Hands the pool a probe node in its first stop(); the probe records that it ran. */
        class PoolProbingCoordinator final : public SushiRuntime::Internal::Graph::OffloadCoordinator
        {
            public:
                void bind(SushiRuntime::Internal::Graph::OffloadSink& sink) override
                {
                    sink_ = &sink;
                }

                void prepare(SushiRuntime::span<const sushi_ptr<Node>>,
                             const std::shared_ptr<const SushiRuntime::PlacementRules>&) override
                {

                }

                [[nodiscard]] bool try_offload(Node&) override
                {
                    return false;
                }

                void on_local_completion(Node&) noexcept override
                {

                }

                /** @brief Resubmits a probe node on the first call and returns without waiting. */
                void stop() noexcept override
                {
                    if (++stop_calls_ > 1 || sink_ == nullptr)
                        return;

                    probe_ = make_sushi<Node>();
                    probe_->mode = Node::ExecutionMode::Host;
                    probe_->submits_device_work_ = false;
                    probe_->native_work = [this] { probe_ran_ = true; };

                    // resubmit() consumes one reference, as it does for a node try_offload() accepted.
                    probe_->add_ref();
                    sink_->resubmit(*probe_);
                }

                /** @brief Returns how many times stop() was called. */
                [[nodiscard]] int stop_calls() const noexcept
                {
                    return stop_calls_;
                }

                /** @brief Returns whether the pool ran the probe the first stop() handed it. */
                [[nodiscard]] bool probe_ran() const noexcept
                {
                    return probe_ran_;
                }

            private:
                /// @brief The scheduler, as bind() received it.
                SushiRuntime::Internal::Graph::OffloadSink* sink_ = nullptr;
                /// @brief The node the first stop() hands to the pool.
                sushi_ptr<Node> probe_;
                /// @brief Calls of stop().
                int stop_calls_ = 0;
                /// @brief Set by the probe node when the pool runs it.
                bool probe_ran_ = false;
        };
    } // namespace

    /** @brief Tests that a host context says it takes no coordinator. */
    TEST(Small_RuntimeContextOffloadSeam, AHostContextRunsNoOffload)
    {
        EXPECT_FALSE(TestSupport::make_host_context()->runs_offload());
    }

    /**
     * @brief shutdown() stops the installed coordinator while the worker pool still runs, so a node
     *        the coordinator hands back during its stop() runs.
     */
    TEST(Medium_RuntimeContextOffloadSeam, ShutdownStopsCoordinatorBeforeEngine)
    {
        const std::shared_ptr<PoolProbingCoordinator> coordinator =
            std::make_shared<PoolProbingCoordinator>();

        {
            const auto context_owner = SushiRuntime::Test::make_context();
            SushiRuntime::Internal::Execution::RuntimeContext& context = *context_owner;
            context.install_offload(coordinator);

            context.shutdown();

            EXPECT_EQ(coordinator->stop_calls(), 1) << "shutdown() did not stop the coordinator";
            EXPECT_TRUE(coordinator->probe_ran())
                << "the worker pool had stopped before the coordinator's stop() returned";
        }

        // The destructor stops the coordinator again, which the seam allows; see README.md.
        EXPECT_EQ(coordinator->stop_calls(), 2);
    }
} // namespace OffloadSeamShutdownTests

namespace RunObserverWiringTests
{
    /** @brief Fixture of the observer wiring test: a host context. */
    class Small_RuntimeContextObservers : public ::testing::Test
    {
        protected:
            /** @brief Builds the host context. */
            void SetUp() override
            {
                context_owner_ = TestSupport::make_host_context();
            }

            /** @brief Returns the context. */
            SushiRuntime::Internal::Execution::RuntimeContext& context() { return *context_owner_; }

        private:
            std::shared_ptr<SushiRuntime::Internal::Execution::RuntimeContext> context_owner_; /**< The test's context. */
    };

    /**
     * @brief Tests that an observer added to the context hears the runs the context delivers until it is removed.
     *
     * The gate rules are tested on RunObserverRegistry, which the context owns.
     */
    TEST_F(Small_RuntimeContextObservers, AnAddedObserverHearsRunsUntilItIsRemoved)
    {
        const auto observer = std::make_shared<SushiRuntime::RecordingObserver>();
        const std::uint64_t id = context().add_run_observer(observer);
        const SushiRuntime::RunObservation observation;
        context().notify_run(observation);
        EXPECT_TRUE(context().wants_device_timing());

        context().remove_run_observer(id);
        context().notify_run(observation);

        EXPECT_EQ(observer->count(), 1u);
        EXPECT_FALSE(context().wants_device_timing());
    }
} // namespace RunObserverWiringTests

using SushiRuntime::Internal::Execution::RuntimeContext;

namespace
{
    /** @brief Builds a host context that records into @p collector. */
    std::shared_ptr<RuntimeContext> context_recording_into(SushiRuntime::Internal::Profile::Collector& collector)
    {
        return RuntimeContext::create_host(
                   1, std::make_shared<SushiRuntime::SeededExecutor>(TestSupport::K_HOST_RUNTIME_SEED),
                   std::make_shared<SushiRuntime::ManualClock>(), nullptr, nullptr, collector)
            .value();
    }
} // namespace

/** @brief Tests that a context built with no collector records into the process-wide one. */
TEST(Small_RuntimeContextCollector, TheDefaultIsTheProcessWideCollector)
{
    const std::shared_ptr<RuntimeContext> context = TestSupport::make_host_context();

    EXPECT_EQ(&context->profile_collector(), &SushiRuntime::Internal::Profile::process_collector());
}

#if SR_ENABLE_PROFILER

/** @brief Tests that a zone the context's device set opens lands in the injected collector, stamped by its clock. */
TEST(Small_RuntimeContextCollector, AnInjectedCollectorSeesTheZonesOfTheContext)
{
    if (SushiRuntime::Internal::Profile::K_COMPILED_LEVEL < 2)
        GTEST_SKIP() << "The wait.queues zone is compiled in at level 2.";
    SushiProfiler::ManualTickSource ticks(100U);
    SushiProfiler::Collector collector(ticks);
    ASSERT_TRUE(collector.open(SushiProfiler::CollectorSettings{}));
    const std::shared_ptr<RuntimeContext> context = context_recording_into(collector);

    ASSERT_TRUE(context->devices().wait_all().has_value());

    SushiProfiler::DrainBatch batch;
    collector.drain(batch);
    ASSERT_EQ(batch.threads.size(), 1U);
    ASSERT_EQ(batch.threads[0].events.size(), 1U);
    EXPECT_EQ(batch.threads[0].events[0].begin, 100U);
    EXPECT_EQ(batch.threads[0].events[0].end, 100U);
}

#endif // SR_ENABLE_PROFILER

/** @brief Tests that the context prices planned copies by the device profile file when it has one. */
namespace TransferCostTests
{
    using namespace SushiRuntime::Internal::Execution;
    using SushiRuntime::Internal::Coherence::DeviceProfile;
    using SushiRuntime::Internal::Coherence::DeviceProfileFile;
    using SushiRuntime::Internal::Coherence::DeviceProfileSet;
    using SushiRuntime::Internal::Coherence::PathProfile;
    using SushiRuntime::Internal::Coherence::TransferPath;

    namespace
    {
        /** @brief Bytes of the copy each test prices. */
        constexpr std::size_t K_BYTES = 1000;

        /** @brief Returns a path in the temporary directory named for the test that asks. */
        std::filesystem::path profile_path(const char* name)
        {
            return std::filesystem::temp_directory_path() / (std::string("sushiruntime_test_") + name + ".txt");
        }

        /** @brief Returns what the context charges a copy of K_BYTES inside device 0 over its first path. */
        double priced(RuntimeContext& context)
        {
            const TransferPath& path = *context.transfer_paths().front();
            const SushiRuntime::MemorySpaceID space(1);
            return context.transfer_cost()(path, space, space, K_BYTES);
        }
    } // namespace

    TEST(Medium_RuntimeContextTransferCost, WithNoProfileFileACopyCostsItsBytes)
    {
        auto context = RuntimeContext::create();
        ASSERT_TRUE(context.has_value()) << context.error().message;

        EXPECT_EQ(priced(**context), static_cast<double>(K_BYTES));
    }

    TEST(Medium_RuntimeContextTransferCost, AFirstStartMeasuresTheDevicesAndWritesTheFileTheNextStartReads)
    {
        SushiRuntime::DeviceFilter cpu_only;
        cpu_only.include_gpu = false;
        cpu_only.include_accelerator = false;
        RuntimeSettings settings;
        const std::filesystem::path file = profile_path("first_start_profile");
        std::filesystem::remove(file);
        settings.device_profile_file = file.string();

        auto first = RuntimeContext::create(cpu_only, nullptr, nullptr, settings);
        if (!first.has_value() && first.error().code == SushiRuntime::ErrorCode::Unsupported)
            GTEST_SKIP() << "No SYCL CPU device: " << first.error().message;
        ASSERT_TRUE(first.has_value()) << first.error().message;
        ASSERT_TRUE(std::filesystem::exists(file));
        const auto written = DeviceProfileFile::read(file);
        ASSERT_TRUE(written.has_value()) << written.error().message;
        const DeviceProfile* profile = written.value().find((*first)->devices().devices().front().key);
        ASSERT_NE(profile, nullptr);
        EXPECT_GT(profile->memory_bandwidth, 0.0);
        EXPECT_GT(profile->base_throughput, 0.0);
        ASSERT_TRUE(profile->host_to_device.has_value());
        ASSERT_TRUE(profile->device_to_host.has_value());
        const double first_price = priced(**first);
        EXPECT_TRUE(std::isfinite(first_price));
        first.value().reset();

        auto second = RuntimeContext::create(cpu_only, nullptr, nullptr, settings);
        ASSERT_TRUE(second.has_value()) << second.error().message;
        const auto reread = DeviceProfileFile::read(file);
        std::filesystem::remove(file);
        ASSERT_TRUE(reread.has_value());

        EXPECT_EQ(reread.value(), written.value());
        EXPECT_EQ(priced(**second), first_price);
    }

    TEST(Medium_RuntimeContextTransferCost, AProfileFilePricesCopiesThroughTheCostModel)
    {
        auto probe = RuntimeContext::create();
        ASSERT_TRUE(probe.has_value()) << probe.error().message;
        const TransferPath& path = *(*probe)->transfer_paths().front();
        DeviceProfile profile;
        profile.set_path(std::string(path.name()), PathProfile{1.0e9, 1.0e-6, {}});
        DeviceProfileSet profiles;
        profiles.set((*probe)->devices().devices().front().key, profile);
        const std::filesystem::path file = profile_path("loaded_profile");
        ASSERT_TRUE(DeviceProfileFile::write(file, profiles));

        RuntimeSettings settings;
        settings.device_profile_file = file.string();
        auto context = RuntimeContext::create({}, nullptr, nullptr, settings);
        std::filesystem::remove(file);
        ASSERT_TRUE(context.has_value()) << context.error().message;

        EXPECT_DOUBLE_EQ(priced(**context), 1.0e-6 + static_cast<double>(K_BYTES) / 1.0e9);
    }

    TEST(Medium_RuntimeContextTransferCost, AFileThatCannotBeReadRefusesTheCreate)
    {
        const std::filesystem::path file = profile_path("malformed_profile");
        {
            std::ofstream out(file);
            out << "format_version 1\nnot a line\n";
        }
        RuntimeSettings settings;
        settings.device_profile_file = file.string();

        auto context = RuntimeContext::create({}, nullptr, nullptr, settings);
        std::filesystem::remove(file);

        ASSERT_FALSE(context.has_value());
        EXPECT_EQ(context.error().code, SushiRuntime::ErrorCode::InvalidArgument);
    }
} // namespace TransferCostTests

namespace WorkSharingTests
{
    using namespace SushiRuntime::Internal::Execution;

    TEST(Medium_RuntimeContextWorkSharing, WithNoProfileFileSharingOffPlansNothing)
    {
        auto context = RuntimeContext::create();
        ASSERT_TRUE(context.has_value()) << context.error().message;

        EXPECT_EQ((*context)->partitioning().sharing(), SushiRuntime::WorkSharing::Off);
        EXPECT_FALSE((*context)->partitioning().is_active());
    }

    TEST(Medium_RuntimeContextWorkSharing, SharingOnWithNoProfileFileSeedsTheStoreFromTheProbeAndPlansLive)
    {
        SushiRuntime::DeviceFilter cpu_only;
        cpu_only.include_gpu = false;
        cpu_only.include_accelerator = false;
        auto context = RuntimeContext::create(cpu_only, nullptr, nullptr, RuntimeSettings{});
        if (!context.has_value() && context.error().code == SushiRuntime::ErrorCode::Unsupported)
            GTEST_SKIP() << "No SYCL CPU device: " << context.error().message;
        ASSERT_TRUE(context.has_value()) << context.error().message;
        ASSERT_EQ((*context)->partitioning().profiles().model(), nullptr);

        (*context)->set_work_sharing(SushiRuntime::WorkSharing::Time);

        const auto model = (*context)->partitioning().profiles().model();
        ASSERT_NE(model, nullptr);
        EXPECT_NE(model->profile((*context)->devices().devices().front().key), nullptr);
        EXPECT_TRUE((*context)->partitioning().is_active());
    }
} // namespace WorkSharingTests

namespace HandlePortTests
{
    using SushiRuntime::Internal::Memory::ElementLayout;
    using SushiRuntime::Internal::Memory::HandlePorts;

    /** @brief Mints and describes a buffer through the ports alone, as a consumer outside execution does. */
    SushiRuntime::MintOutcome mint_described(const HandlePorts& ports, std::size_t bytes)
    {
        const SushiRuntime::MintOutcome minted =
            ports.registry.mint(SushiRuntime::HandleKind::Buffer, SushiRuntime::HandleFlags::None);
        EXPECT_EQ(ports.registry.describe(minted.handle, bytes, ElementLayout{4, 4}, SushiRuntime::MemorySpaceID(0)),
                  SushiRuntime::HandleStatus::Ok);
        return minted;
    }

    /** @brief Tests that a consumer written against HandlePorts mints, reads, counts and retires a handle of the context. */
    TEST(Small_RuntimeContextHandlePorts, APortsOnlyConsumerMintsInspectsAndRetiresAHandle)
    {
        const std::shared_ptr<RuntimeContext> context = TestSupport::make_host_context();
        const HandlePorts ports = context->handle_ports();
        const std::size_t live_before = ports.registry.live_count();

        const SushiRuntime::MintOutcome minted = mint_described(ports, 64);

        EXPECT_EQ(ports.residency_reader.inspect(minted.handle).size, 64U);
        EXPECT_EQ(ports.registry.live_count(), live_before + 1);
        EXPECT_EQ(ports.registry.retire(minted.handle), SushiRuntime::HandleStatus::Ok);
        EXPECT_EQ(ports.registry.live_count(), live_before);
    }

    /** @brief Tests that a host write recorded through the port raises the generation the port reads. */
    TEST(Small_RuntimeContextHandlePorts, AHostWriteRecordedThroughThePortRaisesItsGeneration)
    {
        const std::shared_ptr<RuntimeContext> context = TestSupport::make_host_context();
        const HandlePorts ports = context->handle_ports();
        const SushiRuntime::MintOutcome minted = mint_described(ports, 16);
        const std::uint64_t before = ports.host_writes.host_write_generation();

        EXPECT_EQ(ports.host_writes.record_host_write(minted.handle), SushiRuntime::HandleStatus::Ok);

        EXPECT_GT(ports.host_writes.host_write_generation(), before);
        EXPECT_EQ(ports.host_writes.host_write_of(minted.handle), ports.host_writes.host_write_generation());
    }
} // namespace HandlePortTests
