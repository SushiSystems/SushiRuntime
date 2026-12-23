/**************************************************************************/
/* test_work_sharing.cpp                                                  */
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
 * @file test_work_sharing.cpp
 * @brief Tests a split node whose parts run on this machine and on workers of a Cluster, end to end.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/graph/dynamic_graph.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/api/vocabulary/captures.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/core/work_sharing.hpp>
#include <SushiRuntime/device_profile/cost_model.hpp>
#include <SushiRuntime/device_profile/device_profile.hpp>
#include <SushiRuntime/device_profile/device_profile_set.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/machine/cost_term.hpp>
#include <SushiRuntime/machine/device_description.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/local_part_kernels.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/operand_map.hpp>
#include <SushiRuntime/machine/part_cost.hpp>
#include <SushiRuntime/machine/range_map.hpp>
#include <SushiRuntime/machine/split_join.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/offload_coordination/worker_executor_source.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/partition_session/profile_store.hpp>
#include <SushiRuntime/partitioning/executor_link.hpp>
#include <SushiRuntime/partitioning/speed_curve.hpp>
#include <SushiRuntime/partitioning/split_sizing.hpp>
#include <SushiRuntime/scripted_worker/scripted_worker.hpp>

#include "support/background_run.hpp"
#include "support/eventually.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Internal::Coherence;
using namespace SushiRuntime::Literals;
using TestSupport::BackgroundRun;
using TestSupport::eventually;

namespace
{
    /** @brief Holds the length of the split axis: one word of the output per unit. */
    constexpr std::uint64_t K_EXTENT = 1024;

    /** @brief Holds the bytes of the input every part reads whole. */
    constexpr std::uint64_t K_INPUT_BYTES = K_EXTENT * sizeof(std::uint32_t);

    /** @brief Holds the operations of one unit: 4 * 10^10 over the axis, so the whole node models 4 s at K_RATE. */
    constexpr std::uint64_t K_OPERATIONS_PER_UNIT = 39062500;

    /**
     * @brief Holds the operations a second of a fast executor: the CPU row of default_profile(), which a worker
     *        that reports no profile is priced by.
     */
    constexpr double K_RATE = 1.0e10;

    /** @brief Holds the operations a second of a slow executor: one unit takes it 39 s, past a half of the axis on K_RATE. */
    constexpr double K_SLOW_RATE = 1.0e6;

    /** @brief Holds the pool every seeded profile states, so no buffer of these tests overflows it. */
    constexpr std::uint64_t K_CAPACITY = std::uint64_t{1} << 30;

    /** @brief Holds the memory bandwidth every seeded profile states. */
    constexpr double K_MEMORY_BANDWIDTH = 1.0e10;

    /** @brief Holds the unit where the second part of an even cut begins. */
    constexpr std::uint64_t K_HALF = K_EXTENT / 2;

    /** @brief Holds the word an output holds before any part wrote it. */
    constexpr std::uint32_t K_UNWRITTEN = 0xFFFFFFFFu;

    /** @brief Holds how long a test waits for a dispatch or a run before it fails. */
    constexpr std::chrono::seconds K_WAIT{5};

    /** @brief Names the operation that runs one part. */
    constexpr OperationID K_PART = "work_sharing_cluster.part"_op;

    /** @brief Names the operation that folds the partials of a folding split. */
    constexpr OperationID K_FOLD = "work_sharing_cluster.fold"_op;

    /** @brief Returns input word index: 7 * index + 3. */
    constexpr std::uint32_t input_word(std::uint64_t index)
    {
        return static_cast<std::uint32_t>(7 * index + 3);
    }

    /** @brief Returns the input words. */
    std::vector<std::uint32_t> input_words()
    {
        std::vector<std::uint32_t> words(K_EXTENT);
        for (std::uint64_t index = 0; index < K_EXTENT; ++index)
            words[index] = input_word(index);
        return words;
    }

    /** @brief Returns the words the band node leaves, by hand: input + index = 8 * index + 3. */
    std::vector<std::uint32_t> band_reference()
    {
        std::vector<std::uint32_t> words(K_EXTENT);
        for (std::uint64_t index = 0; index < K_EXTENT; ++index)
            words[index] = static_cast<std::uint32_t>(8 * index + 3);
        return words;
    }

    /** @brief Returns the words the updated output holds before the node runs: 5 * index + 11. */
    std::vector<std::uint32_t> old_words()
    {
        std::vector<std::uint32_t> words(K_EXTENT);
        for (std::uint64_t index = 0; index < K_EXTENT; ++index)
            words[index] = static_cast<std::uint32_t>(5 * index + 11);
        return words;
    }

    /**
     * @brief Returns the words the updating node leaves, by hand: old + input = 12 * index + 14.
     */
    std::vector<std::uint32_t> updated_reference()
    {
        std::vector<std::uint32_t> words(K_EXTENT);
        for (std::uint64_t index = 0; index < K_EXTENT; ++index)
            words[index] = static_cast<std::uint32_t>(12 * index + 14);
        return words;
    }

    /** @brief Holds the sum of the input over [0, 512): 7 * 130816 + 3 * 512. */
    constexpr std::uint32_t K_LOW_PARTIAL = 917248;

    /** @brief Holds the sum of the input over [512, 1024): 7 * 392960 + 3 * 512. */
    constexpr std::uint32_t K_HIGH_PARTIAL = 2752256;

    /** @brief Returns the words the folding node leaves, by hand: the whole sum, 3669504, in word 0, zeros after. */
    std::vector<std::uint32_t> fold_reference()
    {
        std::vector<std::uint32_t> words(K_EXTENT, 0);
        words[0] = K_LOW_PARTIAL + K_HIGH_PARTIAL;
        return words;
    }

    /** @brief Returns the cost of a part: K_OPERATIONS_PER_UNIT a unit, and the whole input plus one word a unit. */
    PartCost part_cost()
    {
        return PartCost{CostTerm{0, K_OPERATIONS_PER_UNIT, 0}, CostTerm{K_INPUT_BYTES, sizeof(std::uint32_t), 0}};
    }

    /** @brief Returns the cost of the whole node, of the kind with no throughput of its own. */
    NodeCost whole_cost()
    {
        NodeCost cost;
        cost.operations = K_OPERATIONS_PER_UNIT * K_EXTENT;
        cost.read_bytes = K_INPUT_BYTES;
        cost.written_bytes = K_INPUT_BYTES;
        return cost;
    }

    /** @brief Returns the executor a profile of rate prices on this machine. */
    SplitExecutor local_executor(double rate)
    {
        return SplitExecutor{SpeedCurve::constant(1.0 / rate), 0.0, nullptr};
    }

    /** @brief Returns the executor a worker of rate is, behind the link a worker has before any transfer measured it. */
    SplitExecutor remote_executor(double rate)
    {
        return SplitExecutor{SpeedCurve::constant(1.0 / rate), 0.0,
                             std::make_shared<const MeasuredLink>(0.0, K_UNMEASURED_LINK_BYTES_PER_SECOND)};
    }

    /** @brief Returns the length of part. */
    std::uint64_t length_of(const SizedPart& part)
    {
        return part.part.end - part.part.begin;
    }

    /**
     * @brief Tests that a fast local executor and an equal worker behind an unmeasured link share the axis 50 to 50.
     *
     * A unit computes in 3.9 ms on either; the worker's part carries 6144 bytes, 49 us at 1.25 * 10^8 bytes a
     * second, under one unit, so the cut stays at 512. The empty executor stands for a device with no rate.
     */
    TEST(Small_WorkSharingClusterPremise, EqualSpeedsAndAnUnmeasuredLinkCutTheAxisInHalves)
    {
        const std::vector<SizedPart> parts =
            size_split(0, K_EXTENT, 1, part_cost(), {local_executor(K_RATE), SplitExecutor{}, remote_executor(K_RATE)});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[0].device, 0u);
        EXPECT_EQ(length_of(parts[0]), K_HALF);
        EXPECT_EQ(parts[1].device, 2u);
        EXPECT_EQ(parts[1].part.begin, K_HALF);
        EXPECT_EQ(parts[1].part.end, K_EXTENT);
    }

    /**
     * @brief Tests that a local executor 10^4 times slower than two equal workers gets no part and the workers halve the axis.
     *
     * A unit takes 39 s locally and the common finish is near 2 s, so the local reach is zero units.
     */
    TEST(Small_WorkSharingClusterPremise, AMuchSlowerMasterLeavesEveryPartToTheWorkers)
    {
        const std::vector<SizedPart> parts =
            size_split(0, K_EXTENT, 1, part_cost(),
                       {local_executor(K_SLOW_RATE), SplitExecutor{}, remote_executor(K_RATE), remote_executor(K_RATE)});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[0].device, 2u);
        EXPECT_EQ(length_of(parts[0]), K_HALF);
        EXPECT_EQ(parts[1].device, 3u);
        EXPECT_EQ(length_of(parts[1]), K_HALF);
    }

    /** @brief Returns profiles that give the first of devices rate operations a second and every other device none. */
    std::shared_ptr<const CostModel> costs_of(const std::vector<DeviceDescription>& devices, double rate)
    {
        DeviceProfileSet profiles;
        for (std::size_t index = 0; index < devices.size(); ++index)
        {
            DeviceProfile profile;
            profile.capacity_bytes = K_CAPACITY;
            profile.memory_bandwidth = K_MEMORY_BANDWIDTH;
            profile.base_throughput = index == 0 ? rate : 0.0;
            profiles.set(devices[index].key, profile);
        }
        return std::make_shared<const CostModel>(std::move(profiles));
    }

    /** @brief Seeds the profile store of runtime with costs_of() its devices; returns whether the store took them. */
    bool seed_profiles(Runtime& runtime, double rate)
    {
        const std::vector<DeviceDescription> devices = runtime.advanced().devices();
        return Internal::ContextAccess::context(runtime).partitioning().profiles().seed(costs_of(devices, rate));
    }

    /** @brief Returns dependencies as the list a command group takes. */
    std::vector<sycl::event> events_of(span<const sycl::event> dependencies)
    {
        return std::vector<sycl::event>(dependencies.begin(), dependencies.end());
    }

    /**
     * @brief Returns a part kernel that writes output[i] = input[i] + i over the part, counting its
     *        calls.
     */
    LocalPartKernels::Kernel band_kernel(std::shared_ptr<std::atomic<int>> runs)
    {
        return [runs](const SplitPart& part, span<const std::uint64_t>, sycl::queue& queue,
                      span<const sycl::event> dependencies, BoundOperands operands)
        {
            const auto* input = static_cast<const std::uint32_t*>(operands.untyped(0));
            auto* output = static_cast<std::uint32_t*>(operands.untyped(1));
            const std::uint64_t first = part.begin;
            runs->fetch_add(1);
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(events_of(dependencies));
                handler.parallel_for(sycl::range<1>(part.end - part.begin), [=](sycl::id<1> unit)
                {
                    const std::uint64_t index = first + unit[0];
                    output[index] = input[index] + static_cast<std::uint32_t>(index);
                });
            });
        };
    }

    /**
     * @brief Returns a part kernel that adds input[i] to output[i] over the part, counting its
     *        calls.
     */
    LocalPartKernels::Kernel updating_kernel(std::shared_ptr<std::atomic<int>> runs)
    {
        return [runs](const SplitPart& part, span<const std::uint64_t>, sycl::queue& queue,
                      span<const sycl::event> dependencies, BoundOperands operands)
        {
            const auto* input = static_cast<const std::uint32_t*>(operands.untyped(0));
            auto* output = static_cast<std::uint32_t*>(operands.untyped(1));
            const std::uint64_t first = part.begin;
            runs->fetch_add(1);
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(events_of(dependencies));
                handler.parallel_for(sycl::range<1>(part.end - part.begin), [=](sycl::id<1> unit)
                {
                    const std::uint64_t index = first + unit[0];
                    output[index] += input[index];
                });
            });
        };
    }

    /** @brief Returns a part kernel that writes the sum of the input over the part at its first word and zeros after. */
    LocalPartKernels::Kernel partial_kernel(std::shared_ptr<std::atomic<int>> runs)
    {
        return [runs](const SplitPart& part, span<const std::uint64_t>, sycl::queue& queue,
                      span<const sycl::event> dependencies, BoundOperands operands)
        {
            const auto* input = static_cast<const std::uint32_t*>(operands.untyped(0));
            auto* partials = static_cast<std::uint32_t*>(operands.untyped(1));
            const std::uint64_t first = part.begin;
            const std::uint64_t end = part.end;
            runs->fetch_add(1);
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(events_of(dependencies));
                handler.single_task([=]
                {
                    std::uint32_t sum = 0;
                    for (std::uint64_t index = first; index < end; ++index)
                    {
                        sum += input[index];
                        partials[index] = 0;
                    }
                    partials[first] = sum;
                });
            });
        };
    }

    /** @brief Returns a fold kernel that keeps the partials it read in seen, then leaves their sum in word 0 and zeros after. */
    LocalPartKernels::Kernel fold_kernel(std::shared_ptr<std::vector<std::uint32_t>> seen)
    {
        return [seen](const SplitPart&, span<const std::uint64_t>, sycl::queue& queue,
                      span<const sycl::event> dependencies, BoundOperands operands)
        {
            auto* partials = static_cast<std::uint32_t*>(operands.untyped(1));
            seen->resize(K_EXTENT);
            const sycl::event kept =
                queue.copy(partials, seen->data(), K_EXTENT, events_of(dependencies));
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(kept);
                handler.single_task([=]
                {
                    std::uint32_t sum = 0;
                    for (std::uint64_t index = 0; index < K_EXTENT; ++index)
                    {
                        sum += partials[index];
                        partials[index] = 0;
                    }
                    partials[0] = sum;
                });
            });
        };
    }

    /** @brief Installs on runtime the part kernel of K_PART, and fold as the kernel of K_FOLD when it holds one. */
    void install_kernels(Runtime& runtime, LocalPartKernels::Kernel part,
                         LocalPartKernels::Kernel fold = LocalPartKernels::Kernel())
    {
        auto kernels = std::make_shared<LocalPartKernels>();
        kernels->register_kernel(K_PART, std::move(part));
        if (fold)
            kernels->register_kernel(K_FOLD, std::move(fold));
        runtime.advanced().install_part_kernels(kernels);
    }

    /** @brief Returns the options of a node that splits on K_PART: operand 0 read whole, operand 1 one word a unit. */
    NodeOptions split_options(SplitJoin join)
    {
        auto split = std::make_shared<NodeSplit>();
        split->axis = 0;
        split->extent = K_EXTENT;
        split->operation = K_PART;
        split->reads = {OperandMap{0, RangeMap{WholeMap{K_INPUT_BYTES}}}};
        split->writes = {OperandMap{1, RangeMap{BandMap{0, sizeof(std::uint32_t)}}}};
        split->cost = part_cost();
        split->join = join;
        NodeOptions options;
        options.cost = whole_cost();
        options.split = split;
        return options;
    }

    /** @brief Records the band node, output[i] = input[i] + i, split on K_PART with no join. */
    void add_band_node(DynamicGraph& world, Buffer<std::uint32_t>& input, Buffer<std::uint32_t>& output)
    {
        world.region(0).add(K_EXTENT, In(input), Out(output),
                            [](std::size_t index, const std::uint32_t* source, std::uint32_t* target)
                            { target[index] = source[index] + static_cast<std::uint32_t>(index); },
                            split_options(SplitJoin{}));
    }

    /**
     * @brief Returns the options of a node that splits on K_PART and whose parts read and write
     *        their words of operand 1.
     */
    NodeOptions updating_options()
    {
        NodeOptions options = split_options(SplitJoin{});
        auto split = std::make_shared<NodeSplit>(*options.split);
        split->reads.push_back(OperandMap{1, RangeMap{BandMap{0, sizeof(std::uint32_t)}}});
        options.split = split;
        return options;
    }

    /** @brief Records the updating node, output[i] += input[i], split on K_PART with no join. */
    void add_updating_node(DynamicGraph& world, Buffer<std::uint32_t>& input,
                           Buffer<std::uint32_t>& output)
    {
        world.region(0).add(K_EXTENT, In(input), InOut(output),
                            [](std::size_t index, const std::uint32_t* source,
                               std::uint32_t* target)
                            { target[index] += source[index]; },
                            updating_options());
    }

    /** @brief Returns a buffer of words shared with the workers of cluster and filled with words. */
    Buffer<std::uint32_t> shared_words(Runtime& runtime, Cluster& cluster, const std::vector<std::uint32_t>& words)
    {
        Buffer<std::uint32_t> buffer = cluster.share(runtime.buffer<std::uint32_t>(K_EXTENT).value());
        EXPECT_TRUE(buffer.write_range({0, K_EXTENT}, words).has_value());
        return buffer;
    }

    /** @brief Returns a registry that holds kernel as the part kernel of K_PART. */
    sushi_ptr<KernelRegistry> part_registry(LocalPartKernels::Kernel kernel)
    {
        sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
        kernels->register_part_kernel(K_PART, std::move(kernel));
        return kernels;
    }

    /** @brief Runs one real worker on a runtime of its own whose first device runs K_RATE operations a second. */
    class PartWorker final
    {
        public:
            /** @brief Seeds the worker's runtime, then builds its agent over the fabric and kernels; nothing runs until start(). */
            PartWorker(InProcessFabric& fabric, sushi_ptr<KernelRegistry> kernels)
                : seeded_(seed_profiles(runtime_, K_RATE)),
                  agent_(runtime_, InProcessTransport::make_worker(fabric), std::move(kernels))
            {

            }

            /** @brief Stops the agent. */
            ~PartWorker()
            {
                agent_.stop();
            }

            PartWorker(const PartWorker&) = delete;
            PartWorker& operator=(const PartWorker&) = delete;
            PartWorker(PartWorker&&) = delete;
            PartWorker& operator=(PartWorker&&) = delete;

            /** @brief Returns whether the store took the seeded profiles a REGISTER reports. */
            [[nodiscard]] bool is_seeded() const noexcept
            {
                return seeded_;
            }

            /** @brief Starts the agent and returns whether its transport started. */
            [[nodiscard]] bool start()
            {
                return agent_.start().is_ok();
            }

            /** @brief Stops the agent, which leaves the cluster. */
            void stop()
            {
                agent_.stop();
            }

            /** @brief Returns what the agent counted. */
            [[nodiscard]] WorkerStatistics statistics() const noexcept
            {
                return agent_.statistics();
            }

        private:
            /// @brief The worker's runtime, with device queues so a part can run; declared first, destroyed last.
            Runtime runtime_ = Runtime::create().value();

            /// @brief Whether the store took the seeded profiles.
            bool seeded_;

            /// @brief The agent under test.
            WorkerAgent agent_;
    };

    /** @brief Returns the facts of a scripted worker with one CPU device, which the master prices by default_profile(). */
    NodeFacts scripted_cpu()
    {
        DeviceFacts device;
        device.kind = DeviceKind::CPU;
        device.name = "scripted-cpu";
        device.memory_bytes = K_CAPACITY;
        return NodeFacts{"scripted-worker", OperatingSystem::Unknown, {}, {device}};
    }
} // namespace

/**
 * @brief Runs each test on a master runtime of its own, whose profile store the test seeds before sharing is on.
 *
 * The store is seeded once per runtime, so no test shares the program's runtime. The fabric is declared before
 * the runtime, which releases its cluster first.
 */
class Medium_WorkSharingCluster : public ::testing::Test
{
    protected:
        /** @brief Creates the master, or skips the test when SYCL gives no runtime. */
        void SetUp() override
        {
            Result<Runtime> created = Runtime::create();
            if (!created.has_value())
                GTEST_SKIP() << "SYCL gives no runtime on this machine.";
            master_.emplace(std::move(created.value()));
        }

        /** @brief Returns the master runtime. */
        Runtime& master()
        {
            return *master_;
        }

        /** @brief Seeds the master's first device at rate operations a second and turns sharing on. */
        void share_work(double rate)
        {
            ASSERT_TRUE(seed_profiles(master(), rate));
            master().set_work_sharing(WorkSharing::Time);
        }

        /// @brief The fabric the master and its workers meet on.
        InProcessFabric fabric_;

        /// @brief The master; empty until SetUp() creates it.
        std::optional<Runtime> master_;
};

/** @brief Tests that a node cut into one local part and one part on a worker leaves the bytes of the whole run. */
TEST_F(Medium_WorkSharingCluster, ALocalAndARemotePartWriteTheBytesOfTheWholeRun)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 1);
    EXPECT_EQ(remote_runs->load(), 1);
}

/** @brief Tests that a master driving one device partitions over it and a worker, one part on each. */
TEST_F(Medium_WorkSharingCluster, AMasterWithOneLocalDeviceAndAWorkerPartitions)
{
    RuntimeConfig config;
    config.devices.include_gpu = false;
    config.devices.include_accelerator = false;
    Result<Runtime> created = Runtime::create(config);
    if (!created.has_value() || created.value().advanced().devices().size() != 1)
        GTEST_SKIP() << "SYCL gives no runtime of exactly one CPU device on this machine.";
    master_.emplace(std::move(created.value()));
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 1);
    EXPECT_EQ(remote_runs->load(), 1);
}

/** @brief Tests that a node whose every part runs on a worker leaves the bytes of the whole run. */
TEST_F(Medium_WorkSharingCluster, PartsOnlyOnWorkersWriteTheBytesOfTheWholeRun)
{
    share_work(K_SLOW_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker first(fabric_, part_registry(band_kernel(remote_runs)));
    PartWorker second(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(first.is_seeded());
    ASSERT_TRUE(second.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(first.start());
    ASSERT_TRUE(second.start());
    ASSERT_TRUE(cluster.wait_for_workers(2, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 0);
    EXPECT_EQ(remote_runs->load(), 2);
}

/** @brief Tests that the statistics count each part sent to a worker, as they count each return. */
TEST_F(Medium_WorkSharingCluster, Regression_ThePartsOfACutNodeCountAsOffloaded)
{
    share_work(K_SLOW_RATE);
    install_kernels(master(), band_kernel(std::make_shared<std::atomic<int>>(0)));
    PartWorker first(fabric_, part_registry(band_kernel(std::make_shared<std::atomic<int>>(0))));
    PartWorker second(fabric_, part_registry(band_kernel(std::make_shared<std::atomic<int>>(0))));
    ASSERT_TRUE(first.is_seeded());
    ASSERT_TRUE(second.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(first.start());
    ASSERT_TRUE(second.start());
    ASSERT_TRUE(cluster.wait_for_workers(2, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(cluster.offloaded(), 2u);
    EXPECT_EQ(cluster.statistics().offloaded, 2u);
    EXPECT_EQ(cluster.statistics().completed_remote, 2u);
}

/**
 * @brief Tests that a node over a buffer the workers do not know runs whole on this machine.
 *
 * The master has one device with a rate, so a node with no part for the worker is not cut and no part
 * kernel runs.
 */
TEST_F(Medium_WorkSharingCluster, Regression_ANodeOverABufferThatWasNotSharedRunsWholeOnThisMachine)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = master().buffer<std::uint32_t>(K_EXTENT).value();
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 0);
    EXPECT_EQ(remote_runs->load(), 0);
}

/** @brief Tests that a graph that ran before a worker came gives it a part in the next run. */
TEST_F(Medium_WorkSharingCluster, Regression_AWorkerThatComesAfterARunGetsAPartOfTheNext)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);
    ASSERT_TRUE(world.run().has_value());
    ASSERT_EQ(local_runs->load(), 0);

    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    ASSERT_TRUE(output.write_range({0, K_EXTENT}, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN)).has_value());
    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 1);
    EXPECT_EQ(remote_runs->load(), 1);
}

/** @brief Tests that a graph built for a worker that has gone runs whole on this machine, and goes on doing so. */
TEST_F(Medium_WorkSharingCluster, Regression_AGraphBuiltForAWorkerThatWentRunsWholeOnThisMachine)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    Graph graph = master().graph();
    graph.add(K_EXTENT, In(input), Out(output),
              [](std::size_t index, const std::uint32_t* source, std::uint32_t* target)
              { target[index] = source[index] + static_cast<std::uint32_t>(index); },
              split_options(SplitJoin{}));
    ASSERT_TRUE(graph.run().has_value());
    ASSERT_EQ(remote_runs->load(), 1);

    worker.stop();
    ASSERT_TRUE(eventually([&cluster] { return cluster.alive_workers() == 0; }, K_WAIT));
    ASSERT_TRUE(output.write_range({0, K_EXTENT}, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN)).has_value());
    ASSERT_TRUE(graph.run().has_value());
    const std::size_t compiles = graph.compile_count();
    ASSERT_TRUE(graph.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 1);
    EXPECT_EQ(graph.compile_count(), compiles);
}

/**
 * @brief Tests that a part on a worker that updates an operand starts from the words the operand
 *        held, run after run.
 */
TEST_F(Medium_WorkSharingCluster, Regression_ARemotePartThatUpdatesAnOperandStartsFromItsOldWords)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), updating_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(updating_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, old_words());
    DynamicGraph world = master().dynamic_graph();
    add_updating_node(world, input, output);

    ASSERT_TRUE(world.run().has_value());
    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), updated_reference());

    ASSERT_TRUE(output.write_range({0, K_EXTENT}, old_words()).has_value());
    cluster.bump_buffer(output.handle());
    ASSERT_TRUE(world.run().has_value());
    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), updated_reference());
    EXPECT_EQ(local_runs->load(), 2);
    EXPECT_EQ(remote_runs->load(), 2);
}

/** @brief Tests that the fold of a split with a part on a worker reads the worker's partial and leaves the whole sum. */
TEST_F(Medium_WorkSharingCluster, AFoldReadsTheRemotePartialAndLeavesTheWholeSum)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    auto seen = std::make_shared<std::vector<std::uint32_t>>();
    install_kernels(master(), partial_kernel(local_runs), fold_kernel(seen));
    PartWorker worker(fabric_, part_registry(partial_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> partials = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    world.region(0).add(K_EXTENT, In(input), Out(partials),
                        [](std::size_t index, const std::uint32_t* source, std::uint32_t* target)
                        {
                            std::uint32_t sum = 0;
                            for (std::size_t word = 0; index == 0 && word < K_EXTENT; ++word)
                                sum += source[word];
                            target[index] = sum;
                        },
                        split_options(SplitJoin{JoinKind::Fold, K_FOLD}));

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(partials.read_range({0, K_EXTENT}).value(), fold_reference());
    EXPECT_EQ(remote_runs->load(), 1);
    ASSERT_EQ(seen->size(), K_EXTENT);
    EXPECT_EQ((*seen)[0], K_LOW_PARTIAL);
    EXPECT_EQ((*seen)[K_HALF], K_HIGH_PARTIAL);
}

/**
 * @brief Tests that a part sent to a worker with no part kernel for it reruns here, the bytes are whole, and the
 *        worker gets no part of a second run.
 */
TEST_F(Medium_WorkSharingCluster, APartAWorkerHasNoKernelForRerunsHereAndTheWorkerGetsNoMoreParts)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, make_sushi<KernelRegistry>());
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    {
        BackgroundRun run(world);
        ASSERT_TRUE(run.succeeded(K_WAIT));
    }
    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(worker.statistics().tasks_failed_part_unsupported, 1u);
    EXPECT_EQ(worker.statistics().tasks_failed_unknown_operation, 0u);

    ASSERT_TRUE(output.write_range({0, K_EXTENT}, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN)).has_value());
    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(worker.statistics().tasks_failed_part_unsupported, 1u);
}

/** @brief Tests that a part held by a worker that is lost reruns here and the bytes are whole. */
TEST_F(Medium_WorkSharingCluster, APartOfALostWorkerRerunsHereAndTheBytesAreWhole)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    ScriptedWorker worker(fabric_, K_PART, DispatchAnswer::Accept);
    worker.report(scripted_cpu());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);

    {
        BackgroundRun run(world);
        ASSERT_TRUE(worker.wait_for_dispatches(1, K_WAIT));
        worker.kill();
        ASSERT_TRUE(run.succeeded(K_WAIT));
    }

    EXPECT_EQ(output.read_range({0, K_EXTENT}).value(), band_reference());
    EXPECT_EQ(local_runs->load(), 2);
}

/** @brief Tests that the successor of a node with a part on a worker reads every share, so its copy is whole. */
TEST_F(Medium_WorkSharingCluster, ASuccessorOfAMixedNodeReadsEveryShare)
{
    share_work(K_RATE);
    auto local_runs = std::make_shared<std::atomic<int>>(0);
    auto remote_runs = std::make_shared<std::atomic<int>>(0);
    install_kernels(master(), band_kernel(local_runs));
    PartWorker worker(fabric_, part_registry(band_kernel(remote_runs)));
    ASSERT_TRUE(worker.is_seeded());
    Cluster cluster = Cluster::attach(master(), InProcessTransport::make_master(fabric_)).value();
    ASSERT_TRUE(worker.start());
    ASSERT_TRUE(cluster.wait_for_workers(1, K_WAIT));
    Buffer<std::uint32_t> input = shared_words(master(), cluster, input_words());
    Buffer<std::uint32_t> output = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, K_UNWRITTEN));
    Buffer<std::uint32_t> copy = shared_words(master(), cluster, std::vector<std::uint32_t>(K_EXTENT, 0));
    DynamicGraph world = master().dynamic_graph();
    add_band_node(world, input, output);
    world.region(0).add(K_EXTENT, In(output), Out(copy),
                        [](std::size_t index, const std::uint32_t* source, std::uint32_t* target)
                        { target[index] = source[index]; });

    ASSERT_TRUE(world.run().has_value());

    EXPECT_EQ(remote_runs->load(), 1);
    EXPECT_EQ(copy.read_range({0, K_EXTENT}).value(), band_reference());
}
