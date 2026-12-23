/**************************************************************************/
/* test_dispatch_executor.cpp                                             */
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
 * @file test_dispatch_executor.cpp
 * @brief Tests DispatchExecutor on a host runtime: admission, kernels, outputs, order and the replies.
 * @see tests/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/dispatch_executor/dispatch_executor.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "support/eventually.hpp"
#include "support/executor_fabric.hpp"
#include "support/fake_instance_memory.hpp"
#include "support/host_runtime.hpp"
#include "support/worker_wire.hpp"
#include "support/made_up_handle.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace TestSupport::WorkerWire;

namespace
{
    /** @brief Holds the cache budget most cases run with. */
    constexpr std::uint64_t K_CACHE_BYTES = 1024 * 1024;

    /** @brief Holds the cache budget of the case whose cache cannot hold an output. */
    constexpr std::uint64_t K_TINY_CACHE_BYTES = 32;

    /** @brief Ends a wait for a pull whose outcome should be set already. */
    constexpr std::chrono::milliseconds K_NO_WAIT{1};

    /** @brief Holds the memory space the buffers of a host kernel are in. */
    constexpr MemorySpaceID K_HOST = Internal::Graph::host_memory_space();

    /** @brief Returns a budget of a total that the host and one device may each use up. */
    CacheBudget budget_of(std::uint64_t total_bytes)
    {
        CacheBudget budget;
        budget.total_bytes = total_bytes;
        budget.host_bytes = total_bytes;
        budget.device_bytes = {total_bytes};
        return budget;
    }

    /**
     * @brief Runs an executor on a host runtime, with the master's end of the connection read
     *        through an ExecutorFabric.
     */
    class Small_DispatchExecutor : public TestSupport::HostRuntimeTest
    {
        protected:
            /** @brief Builds the executor over a cache of @p cache_bytes with @p options. */
            explicit Small_DispatchExecutor(std::uint64_t cache_bytes = K_CACHE_BYTES,
                                            DispatchExecutorOptions options = DispatchExecutorOptions{})
                : kernels_(make_sushi<KernelRegistry>()),
                  cache_(memory_, memory_, budget_of(cache_bytes), clock_),
                  executor_(kernels_, cache_, *fabric_.worker(),
                            Internal::ContextAccess::context(runtime()).devices().count(),
                            runtime().graph(), runtime().interop(), options)
            {

            }

            /** @brief Connects the master and the worker endpoints of the fabric. */
            void SetUp() override
            {
                fabric_.start_master();
                fabric_.start_worker_recording();
                ASSERT_FALSE(fabric_.worker_events().connected().empty());
                master_peer_ = fabric_.worker_events().connected().back();
            }

            /** @brief Queues a dispatch from the master and expects it to be accepted. */
            void enqueue(const Wire::TaskDispatchMessage& dispatch, std::uint32_t chunk_bytes = 0)
            {
                ASSERT_EQ(executor_.enqueue(master_peer_, dispatch, chunk_bytes),
                          EnqueueStatus::Queued);
            }

            /** @brief Runs one batch and lets every reply reach the master. */
            void step()
            {
                ASSERT_TRUE(executor_.step());
                fabric_.settle();
            }

            /** @brief Queues a dispatch, runs its batch and lets the replies through. */
            void run(const Wire::TaskDispatchMessage& dispatch, std::uint32_t chunk_bytes = 0)
            {
                enqueue(dispatch, chunk_bytes);
                step();
            }

            /**
             * @brief Puts an input the master sent into the cache's host memory, valid and
             *        unpinned.
             */
            void preload(const BufferHandle& handle, const std::vector<std::byte>& bytes)
            {
                CacheLease lease;
                ASSERT_EQ(cache_.begin_input(handle, K_HOST, lease), CacheStatus::NeedsPull);
                cache_.accept_chunk(pull_chunk(handle, 0, bytes.size(), bytes), true);
                ASSERT_EQ(cache_.wait_input(K_HOST, K_NO_WAIT, lease), CacheStatus::Ready);
            }

            /** @brief Returns the frames of a type the master received, in order. */
            [[nodiscard]] std::vector<RecordedFrame> received(MessageType type)
            {
                return fabric_.master_events().frames_of(type);
            }

            /** @brief Returns the n-th TASK_RESULT the master received, counted from 0. */
            [[nodiscard]] Wire::TaskResultMessage result(std::size_t index)
            {
                const std::vector<RecordedFrame> frames = received(MessageType::TaskResult);
                if (index >= frames.size())
                {
                    ADD_FAILURE() << "no TASK_RESULT number " << index;
                    return Wire::TaskResultMessage{};
                }
                return decode<Wire::TaskResultMessage>(frames[index]);
            }

            /** @brief Returns the data of the first output chunk a task sent. */
            [[nodiscard]] std::vector<std::byte> first_output_of(std::uint64_t task_id)
            {
                for (const RecordedFrame& frame : received(MessageType::BufferChunk))
                {
                    const Wire::BufferChunkMessage chunk = decode<Wire::BufferChunkMessage>(frame);
                    if (chunk.task_id == task_id)
                        return std::vector<std::byte>(chunk.data.begin(), chunk.data.end());
                }
                ADD_FAILURE() << "task " << task_id << " sent no output chunk";
                return {};
            }

            /// @brief Serves the cache's memory and copies its bytes.
            TestSupport::FakeInstanceMemory memory_;

            /// @brief The two endpoints and the clock they read.
            TestSupport::ExecutorFabric fabric_;

            /// @brief The kernels the executor can run.
            sushi_ptr<KernelRegistry> kernels_;

            /// @brief The clock the cache reads.
            SteadyClock clock_;

            /// @brief The buffers of the tasks.
            WorkerBufferCache cache_;

            /// @brief The executor under test.
            DispatchExecutor executor_;

            /// @brief The name the worker endpoint gives its connection to the master.
            PeerID master_peer_;
    };

    /** @brief Runs the executor over a cache that holds 32 bytes. */
    class Small_DispatchExecutorTinyCache : public Small_DispatchExecutor
    {
        protected:
            /** @brief Builds the executor over the tiny cache. */
            Small_DispatchExecutorTinyCache() : Small_DispatchExecutor(K_TINY_CACHE_BYTES)
            {

            }
    };

    /** @brief Returns options that say the runtime's devices have no queue, as on a host runtime. */
    DispatchExecutorOptions options_without_queues()
    {
        DispatchExecutorOptions options;
        options.has_device_queues = false;
        return options;
    }

    /** @brief Runs the executor as a worker on a host runtime does: its devices have no queue. */
    class Small_DispatchExecutorWithoutQueues : public Small_DispatchExecutor
    {
        protected:
            /** @brief Builds the executor with has_device_queues false. */
            Small_DispatchExecutorWithoutQueues() : Small_DispatchExecutor(K_CACHE_BYTES, options_without_queues())
            {

            }
    };

    /** @brief Returns a host kernel that counts its runs and writes nothing. */
    KernelRegistry::HostKernel counting_host_kernel(int& calls)
    {
        return [&calls](span<const BufferView>, span<const BufferView>, const NodeOptions&)
        {
            ++calls;
        };
    }
} // namespace

/** @brief Tests that an output the cache cannot hold fails the task, and the next one runs. */
TEST_F(Small_DispatchExecutorTinyCache, OutputAllocationFailureFailsTheTask)
{
    int calls = 0;
    const OperationID op(12);
    kernels_->register_host_kernel(op, counting_host_kernel(calls));

    run(dispatch_of(1, op, {}, {handle_of(7, 1, 64)}));
    EXPECT_EQ(result(0).task_id, 1u);
    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::OutputAllocationFailed);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(received(MessageType::BufferChunk).size(), 0u);

    run(dispatch_of(2, op, {}, {handle_of(7, 2, 16)}));
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(executor_.statistics().tasks_failed_output_allocation, 1u);
    EXPECT_EQ(executor_.statistics().tasks_run, 1u);
}

/**
 * @brief Tests that a job that does not fit beside the batch runs in the next one instead of
 *        failing.
 */
TEST_F(Small_DispatchExecutorTinyCache, Regression_AJobThatDoesNotFitBesideTheBatchRunsAfterIt)
{
    int calls = 0;
    const OperationID op(12);
    kernels_->register_host_kernel(op, counting_host_kernel(calls));
    enqueue(dispatch_of(1, op, {}, {handle_of(7, 1, 32)}));
    enqueue(dispatch_of(2, op, {}, {handle_of(8, 1, 32)}));

    step();
    EXPECT_EQ(received(MessageType::TaskResult).size(), 1u);
    EXPECT_EQ(executor_.queue_depth(), 1u) << "the job that did not fit left the queue";
    step();

    EXPECT_EQ(result(1).task_id, 2u);
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(calls, 2);
}

/**
 * @brief Tests that a job that does not fit while stop() runs is still reported, as shutting down.
 */
TEST_F(Small_DispatchExecutor, AJobThatDoesNotFitWhileTheWorkerStopsIsReported)
{
    int calls = 0;
    const OperationID op(12);
    kernels_->register_host_kernel(op, counting_host_kernel(calls));
    memory_.limit(K_HOST, 48);
    memory_.before_next_allocation(
        [this]()
        {
            memory_.before_next_allocation(
                [this]()
                {
                    executor_.stop();
                });
        });
    enqueue(dispatch_of(1, op, {}, {handle_of(7, 1, 32)}));
    enqueue(dispatch_of(2, op, {}, {handle_of(8, 1, 32)}));

    step();

    ASSERT_EQ(received(MessageType::TaskResult).size(), 2u);
    EXPECT_EQ(result(0).task_id, 2u);
    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::ShuttingDown);
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
}

/** @brief Tests that a kernel sees each buffer's size and the output leaves in chunks. */
TEST_F(Small_DispatchExecutor, KernelSeesBufferSizesAndTheOutputLeavesInChunks)
{
    std::size_t input_size = 0;
    std::size_t output_size = 0;
    const OperationID op(13);
    kernels_->register_host_kernel(
        op, [&input_size, &output_size](span<const BufferView> inputs,
                                        span<const BufferView> outputs, const NodeOptions&)
        {
            input_size = inputs[0].size_bytes;
            output_size = outputs[0].size_bytes;
            std::memset(outputs[0].data, 0, outputs[0].size_bytes);
            std::memcpy(outputs[0].data, inputs[0].data, inputs[0].size_bytes);
        });
    const BufferHandle input = handle_of(3, 5, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 1);
    preload(input, bytes);

    run(dispatch_of(1, op, {input}, {handle_of(4, 1, 20)}), 8);

    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(input_size, 12u);
    EXPECT_EQ(output_size, 20u);
    const std::vector<RecordedFrame> chunks = received(MessageType::BufferChunk);
    ASSERT_EQ(chunks.size(), 3u);
    const Wire::BufferChunkMessage first = decode<Wire::BufferChunkMessage>(chunks[0]);
    EXPECT_EQ(first.purpose, Wire::ChunkPurpose::TaskOutput);
    EXPECT_EQ(first.handle.size_bytes, 20u);
    ASSERT_EQ(first.data.size(), 8u);
    EXPECT_EQ(std::memcmp(first.data.data(), bytes.data(), 8), 0);
    EXPECT_EQ(received(MessageType::BufferRequest).size(), 0u) << "a cached input was pulled";
}

/**
 * @brief Tests that a host kernel is handed host memory, which it may touch while any kernel runs.
 */
TEST_F(Small_DispatchExecutor, Regression_AHostKernelIsHandedHostMemory)
{
    std::vector<MemorySpaceID> spaces;
    const OperationID op(24);
    kernels_->register_host_kernel(
        op, [this, &spaces](span<const BufferView> inputs, span<const BufferView> outputs,
                            const NodeOptions&)
        {
            spaces = {memory_.space_of(inputs[0].data), memory_.space_of(outputs[0].data)};
        });
    const BufferHandle input = handle_of(3, 1, 8);
    preload(input, counting_bytes(8, 1));

    run(dispatch_of(1, op, {input}, {handle_of(4, 1, 8)}));

    EXPECT_EQ(spaces, (std::vector<MemorySpaceID>{K_HOST, K_HOST}));
}

/** @brief Tests that an output a master no longer waits for is not kept for the next one. */
TEST_F(Small_DispatchExecutor, Regression_AnOutputOfALostMastersTaskIsNotKept)
{
    const OperationID op(25);
    kernels_->register_host_kernel(
        op, [this](span<const BufferView>, span<const BufferView>, const NodeOptions&)
        {
            executor_.discard_queued();
        });
    const BufferHandle output = handle_of(5, 2, 10);

    run(dispatch_of(1, op, {}, {output}));

    CacheLease lease;
    EXPECT_EQ(cache_.begin_input(output, K_HOST, lease), CacheStatus::NeedsPull)
        << "the bytes of an attempt the master gave up on were served";
}

/** @brief Tests that a task whose output cannot be copied out of its memory fails. */
TEST_F(Small_DispatchExecutor, AnOutputThatCannotBeReadFailsTheTask)
{
    int calls = 0;
    const OperationID op(26);
    kernels_->register_host_kernel(op, counting_host_kernel(calls));
    memory_.refuse_copies();

    run(dispatch_of(1, op, {}, {handle_of(5, 1, 16)}));

    EXPECT_EQ(calls, 1);
    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::KernelFailed);
    EXPECT_EQ(cache_.bytes(), 0u) << "an output nobody read stayed in the cache";
}

/** @brief Tests that an output's chunks come before its TASK_RESULT, which ends the stream. */
TEST_F(Small_DispatchExecutor, OutputStreamEndsWithTheResult)
{
    const OperationID op(16);
    const std::vector<std::byte> bytes = counting_bytes(10, 100);
    kernels_->register_host_kernel(
        op, [&bytes](span<const BufferView>, span<const BufferView> outputs, const NodeOptions&)
        {
            std::memcpy(outputs[0].data, bytes.data(), bytes.size());
        });
    const BufferHandle output = handle_of(5, 2, 10);

    run(dispatch_of(9, op, {}, {output}), 4);

    std::vector<RecordedFrame> frames;
    for (const RecordedFrame& frame : fabric_.master_events().frames())
    {
        if (frame.type == MessageType::TaskAccepted || frame.type == MessageType::BufferChunk ||
            frame.type == MessageType::TaskResult)
            frames.push_back(frame);
    }
    ASSERT_EQ(frames.size(), 5u);
    EXPECT_EQ(frames[0].type, MessageType::TaskAccepted);
    const std::size_t lengths[] = {4, 4, 2};
    std::uint64_t offset = 0;
    for (std::size_t index = 0; index < 3; ++index)
    {
        const RecordedFrame& frame = frames[index + 1];
        ASSERT_EQ(frame.type, MessageType::BufferChunk);
        const Wire::BufferChunkMessage chunk = decode<Wire::BufferChunkMessage>(frame);
        EXPECT_EQ(chunk.task_id, 9u);
        EXPECT_EQ(chunk.handle.version, output.version);
        EXPECT_EQ(chunk.offset, offset);
        ASSERT_EQ(chunk.data.size(), lengths[index]);
        EXPECT_EQ(std::memcmp(chunk.data.data(), bytes.data() + offset, lengths[index]), 0);
        EXPECT_EQ(frame.flags, index == 2 ? Wire::K_FRAME_FLAG_LAST_CHUNK : 0);
        offset += lengths[index];
    }
    ASSERT_EQ(frames[4].type, MessageType::TaskResult);
    const Wire::TaskResultMessage finished = decode<Wire::TaskResultMessage>(frames[4]);
    EXPECT_EQ(finished.status, Wire::TaskResultStatus::Succeeded);
    ASSERT_EQ(finished.outputs.size(), 1u);
    EXPECT_EQ(finished.outputs[0].id, output.id);
}

/** @brief Tests that a release before the stream is read frees the cache, and the stream keeps its bytes. */
TEST_F(Small_DispatchExecutor, AReleasedOutputStillStreamsItsOwnCopy)
{
    const OperationID op(16);
    kernels_->register_host_kernel(
        op, [](span<const BufferView>, span<const BufferView> outputs, const NodeOptions&)
        {
            std::memset(outputs[0].data, 0x5a, outputs[0].size_bytes);
        });
    enqueue(dispatch_of(9, op, {}, {handle_of(5, 2, 10)}), 4);
    ASSERT_TRUE(executor_.step());

    cache_.release(TestSupport::made_up_handle(5));
    EXPECT_EQ(cache_.bytes(), 0u) << "the stream kept the cached output pinned";
    fabric_.settle();

    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(first_output_of(9), std::vector<std::byte>(4, std::byte{0x5a}));
}

/** @brief Tests that a dispatch naming a device the worker lacks fails as KernelFailed. */
TEST_F(Small_DispatchExecutor, DispatchNamingAMissingDeviceFailsTheTask)
{
    int calls = 0;
    const OperationID op(17);
    kernels_->register_host_kernel(op, counting_host_kernel(calls));
    Wire::TaskDispatchMessage missing = dispatch_of(1, op, {}, {handle_of(1, 1, 16)});
    missing.device_index = static_cast<std::uint32_t>(
        Internal::ContextAccess::context(runtime()).devices().count());

    run(missing);
    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::KernelFailed);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(received(MessageType::BufferChunk).size(), 0u);

    run(dispatch_of(2, op, {}, {handle_of(1, 2, 16)}));
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(calls, 1);
}

/** @brief Tests that a part sent to a worker whose devices have no queue is refused as a part it cannot run. */
TEST_F(Small_DispatchExecutorWithoutQueues, PartIsRefusedAsPartUnsupportedAndNeverRuns)
{
    int calls = 0;
    const OperationID op(18);
    kernels_->register_part_kernel(op, [&calls](const SplitPart&, span<const std::uint64_t>, sycl::queue&,
                                                span<const sycl::event>, BoundOperands)
    {
        ++calls;
        return sycl::event();
    });
    Wire::TaskDispatchMessage part = dispatch_of(1, op, {}, {handle_of(1, 1, 16)});
    part.part_first = 0;
    part.part_last = 4;
    part.part_outputs = {Wire::PartOutput{0, ByteRuns{0, 16, 16, 1}}};

    run(part);

    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::PartUnsupported);
    EXPECT_EQ(calls, 0);
    EXPECT_EQ(received(MessageType::BufferChunk).size(), 0u);
}

/** @brief Tests that a part of an operation with no part kernel is PartUnsupported, and a whole node of it UnknownOperation. */
TEST_F(Small_DispatchExecutor, PartWithoutPartKernelIsPartUnsupportedNotUnknownOperation)
{
    const OperationID op(19);
    Wire::TaskDispatchMessage part = dispatch_of(1, op, {}, {handle_of(1, 1, 16)});
    part.part_first = 0;
    part.part_last = 4;
    part.part_outputs = {Wire::PartOutput{0, ByteRuns{0, 16, 16, 1}}};

    run(part);
    run(dispatch_of(2, op, {}, {handle_of(1, 2, 16)}));

    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::PartUnsupported);
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::UnknownOperation);
    EXPECT_EQ(received(MessageType::BufferChunk).size(), 0u);
}

/** @brief Tests that the engine of a host runtime says it runs no queue body, the fact a worker sets has_device_queues from. */
TEST_F(Small_DispatchExecutor, AHostRuntimesEngineRunsNoQueueBody)
{
    EXPECT_FALSE(Internal::ContextAccess::context(runtime()).execution_engine().runs_queue_bodies());
}

/** @brief Tests that a generic lambda registers as a host kernel and runs. */
TEST_F(Small_DispatchExecutor, GenericLambdaRegistersAsAHostKernel)
{
    const OperationID op(14);
    kernels_->register_host_kernel(
        op, [](auto /*inputs*/, auto outputs, const auto& /*metadata*/)
        {
            std::memset(outputs[0].data, 0x5a, outputs[0].size_bytes);
        });

    run(dispatch_of(1, op, {}, {handle_of(8, 1, 4)}));

    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(first_output_of(1), std::vector<std::byte>(4, std::byte{0x5a}));
}

/** @brief Tests that a kernel that throws fails its task and the next task still runs. */
TEST_F(Small_DispatchExecutor, KernelThatThrowsFailsTheTaskAndTheWorkerLives)
{
    int calls = 0;
    const OperationID op(15);
    kernels_->register_host_kernel(
        op, [&calls](span<const BufferView>, span<const BufferView>, const NodeOptions&)
        {
            if (++calls == 1)
                throw std::runtime_error("kernel refused");
        });

    run(dispatch_of(1, op, {}, {handle_of(5, 1, 16)}));
    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::KernelFailed);
    EXPECT_TRUE(result(0).outputs.empty());
    EXPECT_EQ(received(MessageType::BufferChunk).size(), 0u);

    run(dispatch_of(2, op, {}, {handle_of(5, 2, 16)}));
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(executor_.statistics().tasks_failed_kernel, 1u);
    EXPECT_EQ(executor_.statistics().tasks_run, 1u);
}

/** @brief Tests that two dispatches of one batch that write one buffer run in order. */
TEST_F(Small_DispatchExecutor, DispatchesWritingOneBufferRunOneAfterTheOther)
{
    std::vector<std::size_t> order;
    const OperationID op(20);
    kernels_->register_host_kernel(
        op, [&order](span<const BufferView> inputs, span<const BufferView> outputs,
                     const NodeOptions&)
        {
            const std::byte fill = inputs.size() == 1 ? std::byte{0x11} : std::byte{0x22};
            std::memset(outputs[0].data, static_cast<int>(fill), outputs[0].size_bytes);
            order.push_back(inputs.size());
        });
    const BufferHandle input = handle_of(3, 1, 8);
    preload(input, counting_bytes(8, 1));

    enqueue(dispatch_of(1, op, {input}, {handle_of(6, 1, 16)}));
    enqueue(dispatch_of(2, op, {}, {handle_of(6, 2, 16)}));
    step();

    EXPECT_EQ(result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(order, (std::vector<std::size_t>{1, 0})) << "the writers ran out of order";
    EXPECT_EQ(first_output_of(1), std::vector<std::byte>(16, std::byte{0x11}))
        << "the first task sent bytes the second wrote";
    EXPECT_EQ(first_output_of(2), std::vector<std::byte>(16, std::byte{0x22}));
}

/** @brief Tests that a dispatch reading an output of a queued one runs after it, in the next batch. */
TEST_F(Small_DispatchExecutor, ADispatchReadingAQueuedOutputRunsAfterIt)
{
    const OperationID write(22);
    const OperationID copy(23);
    kernels_->register_host_kernel(
        write, [](span<const BufferView>, span<const BufferView> outputs, const NodeOptions&)
        {
            std::memset(outputs[0].data, 0x33, outputs[0].size_bytes);
        });
    kernels_->register_host_kernel(
        copy, [](span<const BufferView> inputs, span<const BufferView> outputs,
                 const NodeOptions&)
        {
            std::memcpy(outputs[0].data, inputs[0].data, outputs[0].size_bytes);
        });
    const BufferHandle produced = handle_of(7, 1, 16);

    enqueue(dispatch_of(1, write, {}, {produced}));
    enqueue(dispatch_of(2, copy, {produced}, {handle_of(8, 1, 16)}));
    step();
    EXPECT_EQ(received(MessageType::TaskResult).size(), 1u) << "the reader joined the writer's batch";
    step();

    EXPECT_EQ(result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(received(MessageType::BufferRequest).size(), 0u)
        << "the reader asked the master for an output this worker makes";
    EXPECT_EQ(first_output_of(2), std::vector<std::byte>(16, std::byte{0x33}));
}

/** @brief Tests that a result leaves when its kernel ends, while another job of its batch still runs. */
TEST_F(Small_DispatchExecutor, Regression_AResultLeavesBeforeTheRestOfItsBatchEnds)
{
    const OperationID quick(25);
    const OperationID waiting(26);
    int calls = 0;
    bool had_left = false;
    kernels_->register_host_kernel(quick, counting_host_kernel(calls));
    kernels_->register_host_kernel(
        waiting,
        [this, &had_left](span<const BufferView>, span<const BufferView>, const NodeOptions&)
        {
            had_left = TestSupport::eventually([this] { return executor_.statistics().tasks_run == 1; },
                                               std::chrono::milliseconds(500));
        });

    enqueue(dispatch_of(1, quick, {}, {handle_of(3, 1, 8)}));
    enqueue(dispatch_of(2, waiting, {}, {handle_of(4, 1, 8)}));
    step();

    EXPECT_TRUE(had_left) << "the first result waited for the whole batch";
    EXPECT_EQ(received(MessageType::TaskResult).size(), 2u);
}

/**
 * @brief Tests that two parts of a node that updates an operand are taken into one batch, though
 *        each reads what the other writes.
 */
TEST_F(Small_DispatchExecutor, PartsThatUpdateOneOperandShareABatch)
{
    const OperationID op(24);
    kernels_->register_part_kernel(op, [](const SplitPart&, span<const std::uint64_t>, sycl::queue&,
                                          span<const sycl::event>, BoundOperands)
    {
        return sycl::event();
    });
    const BufferHandle updated = handle_of(9, 3, 16);
    preload(updated, counting_bytes(16, 1));
    Wire::TaskDispatchMessage low = dispatch_of(1, op, {updated}, {updated});
    low.part_first = 0;
    low.part_last = 2;
    low.part_outputs = {Wire::PartOutput{0, ByteRuns{0, 8, 8, 1}}};
    Wire::TaskDispatchMessage high = dispatch_of(2, op, {updated}, {updated});
    high.part_first = 2;
    high.part_last = 4;
    high.part_outputs = {Wire::PartOutput{0, ByteRuns{8, 8, 8, 1}}};

    enqueue(low);
    enqueue(high);
    step();

    EXPECT_EQ(executor_.queue_depth(), 0u) << "the second part waits for a batch of its own";
}
