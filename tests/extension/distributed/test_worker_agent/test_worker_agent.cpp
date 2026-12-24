/**************************************************************************/
/* test_worker_agent.cpp                                                  */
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
 * @file test_worker_agent.cpp
 * @brief Tests WorkerAgent over an in-process transport: handshake, dispatch, cache and liveness.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>
#include <SushiRuntime/handle/bound_operands.hpp>
#include <SushiRuntime/machine/local_part_kernels.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "support/eventually.hpp"
#include "support/single_frame.hpp"
#include "support/worker_wire.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace TestSupport::WorkerWire;

namespace
{
    /** @brief Bounds every wait on a condition, so a broken agent fails a test and hangs none. */
    constexpr std::chrono::seconds K_WAIT{30};

    /** @brief Holds the connection most tests register the master on. */
    constexpr PeerID K_MASTER{1};

    /**
     * @brief Plays the master of a worker agent over an in-process fabric.
     *
     * It owns the fabric and the master endpoint and records what the worker sends. The worker
     * connects when connect() starts the master endpoint.
     */
    class MasterSide final
    {
        public:
            /** @brief Builds the fabric and the master endpoint, which is not started yet. */
            MasterSide() : master_(InProcessTransport::make_master(fabric_))
            {

            }

            /** @brief Stops the master endpoint before the policy and the recorder go. */
            ~MasterSide()
            {
                master_->stop();
            }

            MasterSide(const MasterSide&) = delete;
            MasterSide& operator=(const MasterSide&) = delete;
            MasterSide(MasterSide&&) = delete;
            MasterSide& operator=(MasterSide&&) = delete;

            /** @brief Returns the fabric the worker endpoint joins. */
            InProcessFabric& fabric() noexcept
            {
                return fabric_;
            }

            /**
             * @brief Waits for the worker's next connection, starting the master when it is the
             *        first, and checks that the master names it @p peer.
             */
            void connect(PeerID peer)
            {
                if (!is_started_)
                {
                    ASSERT_TRUE(master_->start(events_).is_ok());
                    is_started_ = true;
                }
                ++connections_;
                ASSERT_TRUE(events_.wait_for_connections(connections_, K_WAIT));
                EXPECT_EQ(events_.connected()[connections_ - 1], peer);
            }

            /** @brief Encodes a message and sends it to the worker as a frame of the master. */
            template <typename Message>
            void deliver(PeerID peer, const Message& message, std::uint8_t flags = 0)
            {
                std::vector<std::byte> payload;
                ASSERT_EQ(message.encode(payload), Wire::CodecStatus::Ok);
                if (flags == 0)
                {
                    EXPECT_EQ(master_->send(peer, Message::K_TYPE,
                                            span<const std::byte>(payload.data(), payload.size())),
                              SendStatus::Queued);
                    return;
                }

                OutboundFrame frame;
                frame.type = Message::K_TYPE;
                frame.flags = flags;
                frame.payload = std::move(payload);
                EXPECT_EQ(master_->send_stream(
                              peer, std::make_unique<TestSupport::SingleFrame>(std::move(frame))),
                          SendStatus::Queued);
            }

            /** @brief Closes the connection from the master's end; the worker hears it end. */
            void lose(PeerID peer)
            {
                master_->close_peer(peer);
            }

            /** @brief Waits until a number of frames of a type arrived from the worker. */
            [[nodiscard]] bool wait_for(MessageType type, std::size_t count)
            {
                return events_.wait_for_frames(type, count, K_WAIT);
            }

            /** @brief Returns the number of frames of a type that arrived from the worker. */
            [[nodiscard]] std::size_t count(MessageType type) const
            {
                return events_.frame_count(type);
            }

            /** @brief Returns the frames of a type in the order they arrived. */
            [[nodiscard]] std::vector<RecordedFrame> frames_of(MessageType type) const
            {
                return events_.frames_of(type);
            }

        private:
            /// @brief The fabric the master and the worker share.
            InProcessFabric fabric_;

            /// @brief What the master endpoint receives; it outlives the endpoint.
            RecordingTransportEvents events_;

            /// @brief The master endpoint.
            std::shared_ptr<InProcessTransport> master_;

            /// @brief Whether the master endpoint was started.
            bool is_started_ = false;

            /// @brief The connections the test has asked for so far.
            std::size_t connections_ = 0;
    };

    /** @brief Returns a kernel that counts its runs and writes nothing. */
    KernelRegistry::Kernel counting_kernel(std::atomic<int>& calls)
    {
        return [&calls](sycl::queue&, span<const BufferView>, span<const BufferView>,
                        const NodeOptions&)
        {
            ++calls;
            return sycl::event{};
        };
    }

    /** @brief Returns whether @p condition held before K_WAIT passed. */
    template <typename Condition>
    bool eventually(Condition condition)
    {
        return TestSupport::eventually(std::move(condition), K_WAIT);
    }

    /**
     * @brief Lets kernels enter, wait a bounded time for partners, and leave, and keeps the
     *        most that were inside at once.
     */
    class Rendezvous final
    {
        public:
            /**
             * @brief Enters, waits until @p count kernels have entered or @p limit passed,
             *        then leaves.
             */
            void meet(std::size_t count, std::chrono::milliseconds limit)
            {
                std::unique_lock<std::mutex> lock(mutex_);
                ++entered_;
                ++inside_;
                most_ = std::max(most_, inside_);
                changed_.notify_all();
                changed_.wait_for(lock, limit, [this, count] { return entered_ >= count; });
                --inside_;
            }

            /** @brief Returns the most kernels that were inside at once. */
            [[nodiscard]] std::size_t most() const
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                return most_;
            }

        private:
            /// @brief Guards the counts.
            mutable std::mutex mutex_;

            /// @brief Wakes the waiters when a kernel enters.
            std::condition_variable changed_;

            /// @brief Kernels that entered.
            std::size_t entered_ = 0;

            /// @brief Kernels inside now.
            std::size_t inside_ = 0;

            /// @brief The most kernels inside at once.
            std::size_t most_ = 0;
    };

    /**
     * @brief Holds a worker agent over a worker endpoint of an in-process fabric, and plays its
     *        master.
     *
     * A test registers its kernels and sets the options, then calls start().
     */
    class AgentRig final
    {
        public:
            /**
             * @brief Builds the rig on a runtime over every device; the agent is built by start().
             */
            AgentRig() : AgentRig(Runtime::create().value())
            {

            }

            /**
             * @brief Builds the rig on a runtime the kernels run on; the agent is built by start().
             */
            explicit AgentRig(Runtime runtime)
                : worker(InProcessTransport::make_worker(master.fabric())),
                  kernels(make_sushi<KernelRegistry>()), runtime_(std::move(runtime))
            {
                options.name = "worker-a";
                options.max_jobs = 16;
                options.cache_bytes = 1024 * 1024;
                options.heartbeat_interval = std::chrono::milliseconds(60000);
            }

            /** @brief Stops the agent, which stops its endpoint. */
            ~AgentRig()
            {
                if (agent_.has_value())
                    agent_->stop();
            }

            AgentRig(const AgentRig&) = delete;
            AgentRig& operator=(const AgentRig&) = delete;
            AgentRig(AgentRig&&) = delete;
            AgentRig& operator=(AgentRig&&) = delete;

            /** @brief Builds and starts the agent with the options and kernels set so far. */
            void start()
            {
                agent_.emplace(runtime_, worker, kernels, std::move(options));
                const TransportResult started = agent_->start();
                ASSERT_TRUE(started.is_ok()) << started.message;
            }

            /** @brief Returns the agent; start() was called. */
            WorkerAgent& agent()
            {
                return *agent_;
            }

            /** @brief Returns whether the agent stopped its endpoint, which then sends nothing. */
            [[nodiscard]] bool is_worker_stopped() const
            {
                return worker->send(PeerID{0}, MessageType::Ping, span<const std::byte>()) ==
                       SendStatus::Stopped;
            }

            /**
             * @brief Answers the REGISTER of a new connection with WELCOME.
             * @param peer The master's name for the connection.
             */
            void register_master(PeerID peer, std::uint64_t session_id,
                                 std::uint32_t liveness_timeout_ms = 0,
                                 std::uint32_t chunk_bytes = 4096)
            {
                master.connect(peer);
                // A worker reconnects on its own, so its REGISTER may come before this call.
                ASSERT_TRUE(eventually([&]
                                       {
                                           return !frames_on(peer, MessageType::Register).empty();
                                       }));
                const std::uint64_t registrations = agent_->statistics().registrations;
                master.deliver(peer,
                               welcome_of(peer, session_id, liveness_timeout_ms, chunk_bytes));
                ASSERT_TRUE(eventually([&]
                                       {
                                           return agent_->statistics().registrations >
                                                  registrations;
                                       }));
            }

            /** @brief Returns the frames of a type that arrived on the connection @p peer. */
            [[nodiscard]] std::vector<RecordedFrame> frames_on(PeerID peer, MessageType type) const
            {
                std::vector<RecordedFrame> frames = master.frames_of(type);
                frames.erase(std::remove_if(frames.begin(), frames.end(),
                                            [peer](const RecordedFrame& frame)
                                            {
                                                return frame.peer != peer;
                                            }),
                             frames.end());
                return frames;
            }

            /** @brief Returns the n-th TASK_RESULT sent, counted from 0. */
            [[nodiscard]] Wire::TaskResultMessage result(std::size_t index) const
            {
                const std::vector<RecordedFrame> frames = master.frames_of(MessageType::TaskResult);
                if (index >= frames.size())
                {
                    ADD_FAILURE() << "no TASK_RESULT number " << index;
                    return Wire::TaskResultMessage{};
                }
                return decode<Wire::TaskResultMessage>(frames[index]);
            }

            /**
             * @brief Returns the bytes of the output chunks a task sent, in the order they came.
             */
            [[nodiscard]] std::vector<std::byte> output_of(std::uint64_t task_id) const
            {
                std::vector<std::byte> bytes;
                for (const RecordedFrame& frame : master.frames_of(MessageType::BufferChunk))
                {
                    const Wire::BufferChunkMessage chunk = decode<Wire::BufferChunkMessage>(frame);
                    if (chunk.task_id == task_id)
                        bytes.insert(bytes.end(), chunk.data.begin(), chunk.data.end());
                }
                return bytes;
            }

            /** @brief Dispatches a task and waits for the result number @p results. */
            void run(PeerID peer, const Wire::TaskDispatchMessage& dispatch, std::size_t results)
            {
                master.deliver(peer, dispatch);
                ASSERT_TRUE(master.wait_for(MessageType::TaskResult, results));
            }

            /** @brief Returns the number of devices the worker's runtime has. */
            [[nodiscard]] std::size_t device_count() const
            {
                return runtime_.topology().devices.size();
            }

            /** @brief Returns the context of device 0. */
            [[nodiscard]] sycl::context first_context() const
            {
                return runtime_.advanced().queue(DeviceIndex{0}).get_context();
            }

            /**
             * @brief Returns the first device after device 0 whose context is, or is not, device
             *        0's.
             * @param shared True for a device in device 0's context, false for one outside it.
             */
            [[nodiscard]] std::optional<std::uint32_t> other_device(bool shared) const
            {
                const AdvancedControls advanced = runtime_.advanced();
                for (std::size_t device = 1; device < advanced.device_count(); ++device)
                    if ((advanced.queue(DeviceIndex{device}).get_context() == first_context()) ==
                        shared)
                        return static_cast<std::uint32_t>(device);
                return std::nullopt;
            }

            /** @brief Plays the master: owns the fabric, sends frames and records the replies. */
            MasterSide master;

            /** @brief The worker endpoint the agent runs on. */
            std::shared_ptr<InProcessTransport> worker;

            /** @brief The kernels a test registers before start(). */
            sushi_ptr<KernelRegistry> kernels;

            /** @brief The options start() moves into the agent. */
            WorkerAgentOptions options;

        private:
            /// @brief The runtime the kernels run on.
            Runtime runtime_;

            /// @brief The agent under test; built by start().
            std::optional<WorkerAgent> agent_;
    };
} // namespace

/** @brief Tests that a kernel sees each buffer's size and its output leaves in chunks. */
TEST(Medium_DispatchExecutorTest, KernelSeesBufferSizes)
{
    std::atomic<std::size_t> input_size{0};
    std::atomic<std::size_t> output_size{0};
    AgentRig rig;
    const OperationID op(13);
    rig.kernels->register_host_kernel(
        op, [&input_size, &output_size](span<const BufferView> inputs,
                                        span<const BufferView> outputs, const NodeOptions&)
        {
            input_size = inputs[0].size_bytes;
            output_size = outputs[0].size_bytes;
            std::memset(outputs[0].data, 0, outputs[0].size_bytes);
            std::memcpy(outputs[0].data, inputs[0].data, inputs[0].size_bytes);
        });
    rig.start();
    rig.register_master(K_MASTER, 7, 0, 8);

    const BufferHandle input = handle_of(3, 5, 12);
    const BufferHandle output = handle_of(4, 1, 20);
    const std::vector<std::byte> bytes = counting_bytes(12, 1);
    rig.master.deliver(K_MASTER, dispatch_of(1, op, {input}, {output}));

    ASSERT_TRUE(rig.master.wait_for(MessageType::BufferRequest, 1));
    const Wire::BufferRequestMessage request = decode<Wire::BufferRequestMessage>(
        rig.master.frames_of(MessageType::BufferRequest)[0]);
    EXPECT_EQ(request.id, input.id);
    EXPECT_EQ(request.version, input.version);

    rig.master.deliver(K_MASTER, pull_chunk(input, 0, 8, bytes));
    rig.master.deliver(K_MASTER, pull_chunk(input, 8, 4, bytes),
                           Wire::K_FRAME_FLAG_LAST_CHUNK);

    ASSERT_TRUE(rig.master.wait_for(MessageType::TaskResult, 1));
    EXPECT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(input_size.load(), 12u);
    EXPECT_EQ(output_size.load(), 20u);

    const std::vector<RecordedFrame> chunks = rig.master.frames_of(MessageType::BufferChunk);
    ASSERT_EQ(chunks.size(), 3u);
    const Wire::BufferChunkMessage first = decode<Wire::BufferChunkMessage>(chunks[0]);
    EXPECT_EQ(first.purpose, Wire::ChunkPurpose::TaskOutput);
    EXPECT_EQ(first.handle.size_bytes, 20u);
    ASSERT_EQ(first.data.size(), 8u);
    EXPECT_EQ(std::memcmp(first.data.data(), bytes.data(), 8), 0);
}

/** @brief Tests that two dispatches that name two devices run on those two devices. */
TEST(Medium_DispatchExecutorTest, DispatchRunsOnTheDeviceItNames)
{
    AgentRig rig;
    if (rig.device_count() < 2)
        GTEST_SKIP() << "The worker has one device.";

    std::mutex mutex;
    std::vector<sycl::device> ran_on;
    const OperationID op(16);
    rig.kernels->register_kernel(
        op, KernelRegistry::Kernel(
                [&mutex, &ran_on](sycl::queue& queue, span<const BufferView>,
                                  span<const BufferView> outputs, const NodeOptions&)
                {
                    const std::lock_guard<std::mutex> lock(mutex);
                    ran_on.push_back(queue.get_device());
                    return queue.memset(outputs[0].data, 0, outputs[0].size_bytes);
                }));
    rig.start();
    rig.register_master(K_MASTER, 7);

    Wire::TaskDispatchMessage first = dispatch_of(1, op, {}, {handle_of(1, 1, 16)});
    first.device_index = 0;
    rig.run(K_MASTER, first, 1);
    Wire::TaskDispatchMessage second = dispatch_of(2, op, {}, {handle_of(2, 1, 16)});
    second.device_index = 1;
    rig.run(K_MASTER, second, 2);

    EXPECT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(rig.result(1).status, Wire::TaskResultStatus::Succeeded);
    const std::lock_guard<std::mutex> lock(mutex);
    ASSERT_EQ(ran_on.size(), 2u);
    EXPECT_NE(ran_on[0], ran_on[1]);
}

/** @brief Tests that a buffer one device wrote is read by a task on a device of another context. */
TEST(Medium_DispatchExecutorTest, ADeviceOutsideTheFirstOnesContextReadsWhatItWrote)
{
    AgentRig rig;
    const std::optional<std::uint32_t> outside = rig.other_device(false);
    if (!outside)
        GTEST_SKIP() << "No device lies outside device 0's context.";
    const OperationID fill(20);
    const OperationID copy(27);
    rig.kernels->register_kernel(
        fill, [](sycl::queue& queue, span<const BufferView>, span<const BufferView> outputs,
                 const NodeOptions&)
        {
            return queue.memset(outputs[0].data, 0x2A, outputs[0].size_bytes);
        });
    rig.kernels->register_kernel(
        copy, [](sycl::queue& queue, span<const BufferView> inputs,
                 span<const BufferView> outputs, const NodeOptions&)
        {
            return queue.memcpy(outputs[0].data, inputs[0].data, outputs[0].size_bytes);
        });
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.run(K_MASTER, dispatch_of(1, fill, {}, {handle_of(1, 1, 16)}), 1);
    Wire::TaskDispatchMessage second =
        dispatch_of(2, copy, {handle_of(1, 1, 16)}, {handle_of(2, 1, 16)});
    second.device_index = *outside;
    rig.run(K_MASTER, second, 2);

    ASSERT_EQ(rig.result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(rig.master.count(MessageType::BufferRequest), 0u) << "the worker held the buffer";
    EXPECT_EQ(rig.output_of(2), std::vector<std::byte>(16, std::byte{0x2A}));
}

/**
 * @brief Tests that a pull, a queue kernel and the reply leave device memory untouched by the host.
 *
 * The runtime keeps Device memory on guarded pages, so a host access outside the run that holds the
 * kernel ends the process.
 */
TEST(Medium_DispatchExecutorTest, Regression_NoThreadOfAWorkerTouchesDeviceMemoryOnTheHost)
{
    RuntimeConfig config;
    config.devices.include_gpu = false;
    config.devices.include_accelerator = false;
    config.guard_device_memory = true;
    Result<Runtime> guarded = Runtime::create(config);
    if (!guarded.has_value())
        GTEST_SKIP() << "No SYCL CPU device: " << guarded.error().message;
    AgentRig rig(std::move(guarded.value()));
    const OperationID op(28);
    rig.kernels->register_kernel(
        op, [](sycl::queue& queue, span<const BufferView> inputs, span<const BufferView> outputs,
               const NodeOptions&)
        {
            return queue.memcpy(outputs[0].data, inputs[0].data, outputs[0].size_bytes);
        });
    rig.start();
    rig.register_master(K_MASTER, 7, 0, 8);
    const BufferHandle input = handle_of(3, 5, 12);
    const std::vector<std::byte> bytes = counting_bytes(12, 1);

    rig.master.deliver(K_MASTER, dispatch_of(1, op, {input}, {handle_of(4, 1, 12)}));
    ASSERT_TRUE(rig.master.wait_for(MessageType::BufferRequest, 1));
    rig.master.deliver(K_MASTER, pull_chunk(input, 0, 8, bytes));
    rig.master.deliver(K_MASTER, pull_chunk(input, 8, 4, bytes), Wire::K_FRAME_FLAG_LAST_CHUNK);

    ASSERT_TRUE(rig.master.wait_for(MessageType::TaskResult, 1));
    ASSERT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(rig.output_of(1), bytes);
}

namespace
{
/** @brief Returns the kind @p context reads back from memory allocated as @p kind. */
sycl::usm::alloc kind_read_back(sycl::usm::alloc kind, const sycl::context& context)
{
    void* const block = sycl::malloc(16, context.get_devices().front(), context, kind);
    const sycl::usm::alloc read = sycl::get_pointer_type(block, context);
    sycl::free(block, context);
    return read;
}
} // namespace

/**
 * @brief Tests that a queue kernel is handed device memory and a host kernel pinned host memory.
 *
 * A CPU backend may read both kinds back as host memory, so each is held to what the backend reads
 * from an allocation of that kind.
 */
TEST(Medium_DispatchExecutorTest, AKernelIsHandedTheMemoryOfItsKind)
{
    AgentRig rig;
    const sycl::context context = rig.first_context();
    std::atomic<sycl::usm::alloc> on_queue{sycl::usm::alloc::unknown};
    std::atomic<sycl::usm::alloc> on_host{sycl::usm::alloc::unknown};
    const OperationID queue_op(29);
    const OperationID host_op(30);
    rig.kernels->register_kernel(
        queue_op, [&](sycl::queue& queue, span<const BufferView>, span<const BufferView> outputs,
                      const NodeOptions&)
        {
            on_queue = sycl::get_pointer_type(outputs[0].data, context);
            return queue.memset(outputs[0].data, 0, outputs[0].size_bytes);
        });
    rig.kernels->register_host_kernel(
        host_op, [&](span<const BufferView>, span<const BufferView> outputs, const NodeOptions&)
        {
            on_host = sycl::get_pointer_type(outputs[0].data, context);
            std::memset(outputs[0].data, 0, outputs[0].size_bytes);
        });
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.run(K_MASTER, dispatch_of(1, queue_op, {}, {handle_of(1, 1, 16)}), 1);
    rig.run(K_MASTER, dispatch_of(2, host_op, {}, {handle_of(2, 1, 16)}), 2);

    EXPECT_EQ(on_queue.load(), kind_read_back(sycl::usm::alloc::device, context));
    EXPECT_EQ(on_host.load(), kind_read_back(sycl::usm::alloc::host, context));
}

namespace
{
/**
 * @brief Delivers two dispatches so that the worker records them in one run: the first waits
 *        for its input while the second is queued, then the input arrives.
 * @param input The first dispatch's only input; @p bytes holds its size_bytes.
 */
void deliver_as_one_batch(AgentRig& rig, const Wire::TaskDispatchMessage& first,
                          const Wire::TaskDispatchMessage& second, const BufferHandle& input,
                          const std::vector<std::byte>& bytes)
{
    const std::size_t requests = rig.master.count(MessageType::BufferRequest);
    const std::size_t accepted = rig.master.count(MessageType::TaskAccepted);
    rig.master.deliver(K_MASTER, first);
    ASSERT_TRUE(rig.master.wait_for(MessageType::BufferRequest, requests + 1));
    rig.master.deliver(K_MASTER, second);
    ASSERT_TRUE(rig.master.wait_for(MessageType::TaskAccepted, accepted + 2));
    rig.master.deliver(K_MASTER,
                           pull_chunk(input, 0, static_cast<std::size_t>(input.size_bytes), bytes),
                           Wire::K_FRAME_FLAG_LAST_CHUNK);
}
} // namespace

/** @brief Tests that two dispatches over disjoint buffers have their kernels in flight at once. */
TEST(Medium_DispatchExecutorTest, DispatchesOverDisjointBuffersAreInFlightTogether)
{
    AgentRig rig;
    Rendezvous rendezvous;
    std::mutex mutex;
    std::vector<sycl::device> ran_on;
    const OperationID op(19);
    rig.kernels->register_kernel(
        op, KernelRegistry::Kernel(
                [&](sycl::queue& queue, span<const BufferView>, span<const BufferView> outputs,
                    const NodeOptions&)
                {
                    {
                        const std::lock_guard<std::mutex> lock(mutex);
                        ran_on.push_back(queue.get_device());
                    }
                    rendezvous.meet(
                        2, std::chrono::duration_cast<std::chrono::milliseconds>(K_WAIT));
                    return queue.memset(outputs[0].data, 0, outputs[0].size_bytes);
                }));
    rig.start();
    rig.register_master(K_MASTER, 7);

    // A second device of device 0's context when the worker has one; otherwise device 0 twice.
    const std::uint32_t second_device = rig.other_device(true).value_or(0u);
    const BufferHandle input = handle_of(3, 1, 8);
    Wire::TaskDispatchMessage first = dispatch_of(1, op, {input}, {handle_of(4, 1, 16)});
    first.device_index = 0;
    Wire::TaskDispatchMessage second = dispatch_of(2, op, {}, {handle_of(5, 1, 16)});
    second.device_index = second_device;
    deliver_as_one_batch(rig, first, second, input, counting_bytes(8, 1));

    ASSERT_TRUE(rig.master.wait_for(MessageType::TaskResult, 2));
    EXPECT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(rig.result(1).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(rendezvous.most(), 2u) << "the second kernel entered only after the first left";
    if (second_device != 0u)
    {
        const std::lock_guard<std::mutex> lock(mutex);
        ASSERT_EQ(ran_on.size(), 2u);
        EXPECT_NE(ran_on[0], ran_on[1]);
    }
}

/** @brief Tests that losing the master ends a pull that has no idle timeout. */
TEST(Medium_DispatchExecutorTest, DisconnectEndsAnOpenInputPull)
{
    std::atomic<int> calls{0};
    AgentRig rig;
    const OperationID op(18);
    rig.kernels->register_kernel(op, counting_kernel(calls));
    // With no idle timeout the pull ends only when something ends it.
    rig.options.pull_idle_timeout = std::chrono::milliseconds(0);
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.master.deliver(K_MASTER, dispatch_of(1, op, {handle_of(3, 5, 12)}, {}));
    ASSERT_TRUE(rig.master.wait_for(MessageType::BufferRequest, 1));

    rig.master.lose(K_MASTER);

    ASSERT_TRUE(eventually([&]
                           {
                               return rig.agent().statistics().tasks_failed_input_unavailable == 1;
                           }))
        << "the exec thread still waits for an input no master will send";
    EXPECT_EQ(calls.load(), 0);
    EXPECT_EQ(rig.agent().statistics().cache_bytes, 0u) << "the abandoned pull kept its allocation";

    // The exec thread is free again: a task of the next connection runs.
    const PeerID next{2};
    rig.register_master(next, 7);
    const std::size_t results = rig.master.count(MessageType::TaskResult);
    rig.run(next, dispatch_of(2, op, {}, {}), results + 1);
    EXPECT_EQ(rig.result(results).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(calls.load(), 1);
}

namespace
{
    /** @brief Holds the elements the part tests write. */
    constexpr std::uint64_t K_PART_EXTENT = 8;

    /** @brief Returns the value the part kernel writes at @p index, computed here as the oracle. */
    constexpr std::uint32_t tripled(std::uint64_t index)
    {
        return static_cast<std::uint32_t>(index * 3 + 1);
    }

    /** @brief Returns a part kernel that writes tripled(index) into operand 0 over the part's range. */
    LocalPartKernels::Kernel tripling_part_kernel()
    {
        return [](const SplitPart& part, span<const std::uint64_t>, sycl::queue& queue,
                  span<const sycl::event> dependencies, BoundOperands operands)
        {
            std::uint32_t* const output = static_cast<std::uint32_t*>(operands.untyped(0));
            const std::uint64_t first = part.begin;
            const std::vector<sycl::event> after(dependencies.begin(), dependencies.end());
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(after);
                handler.parallel_for(sycl::range<1>(part.end - part.begin), [=](sycl::id<1> unit)
                {
                    output[first + unit[0]] = tripled(first + unit[0]);
                });
            });
        };
    }

    /**
     * @brief Returns a part kernel that adds one to each word of operand 0 over the part's range.
     */
    LocalPartKernels::Kernel incrementing_part_kernel()
    {
        return [](const SplitPart& part, span<const std::uint64_t>, sycl::queue& queue,
                  span<const sycl::event> dependencies, BoundOperands operands)
        {
            std::uint32_t* const words = static_cast<std::uint32_t*>(operands.untyped(0));
            const std::uint64_t first = part.begin;
            const std::vector<sycl::event> after(dependencies.begin(), dependencies.end());
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(after);
                handler.parallel_for(sycl::range<1>(part.end - part.begin),
                                     [=](sycl::id<1> unit) { words[first + unit[0]] += 1; });
            });
        };
    }

    /** @brief Returns a dispatch of the part [first, last) of @p op that writes one output of K_PART_EXTENT words. */
    Wire::TaskDispatchMessage part_dispatch_of(std::uint64_t task_id, OperationID op, std::uint64_t output_id,
                                               std::uint64_t first, std::uint64_t last)
    {
        Wire::TaskDispatchMessage dispatch =
            dispatch_of(task_id, op, {}, {handle_of(output_id, 1, K_PART_EXTENT * sizeof(std::uint32_t))});
        dispatch.part_first = first;
        dispatch.part_last = last;
        const std::uint64_t bytes = (last - first) * sizeof(std::uint32_t);
        dispatch.part_outputs = {Wire::PartOutput{0, ByteRuns{first * sizeof(std::uint32_t), bytes, bytes, 1}}};
        return dispatch;
    }

    /** @brief Returns the words of the output a task streamed back, placed at their chunk offsets. */
    std::vector<std::uint32_t> output_words_of(const AgentRig& rig, std::uint64_t task_id)
    {
        std::vector<std::uint32_t> words(K_PART_EXTENT, 0);
        for (const RecordedFrame& frame : rig.master.frames_of(MessageType::BufferChunk))
        {
            const Wire::BufferChunkMessage chunk = decode<Wire::BufferChunkMessage>(frame);
            if (chunk.task_id == task_id)
                std::memcpy(reinterpret_cast<std::byte*>(words.data()) + chunk.offset, chunk.data.data(),
                            chunk.data.size());
        }
        return words;
    }

    /**
     * @brief Runs @p part, whose one input the worker pulls, and answers the pull with @p bytes.
     * @param pulls The pulls and results the worker has sent once this part has ended.
     */
    void run_pulling_part(AgentRig& rig, const Wire::TaskDispatchMessage& part, std::size_t pulls,
                          const std::vector<std::byte>& bytes)
    {
        rig.master.deliver(K_MASTER, part);
        ASSERT_TRUE(rig.master.wait_for(MessageType::BufferRequest, pulls));
        rig.master.deliver(K_MASTER, pull_chunk(part.inputs.front(), 0, bytes.size(), bytes),
                           Wire::K_FRAME_FLAG_LAST_CHUNK);
        ASSERT_TRUE(rig.master.wait_for(MessageType::TaskResult, pulls));
    }
} // namespace

/** @brief Tests that two parts run on a worker over their sub-ranges give the words of the whole range. */
TEST(Medium_DispatchExecutorTest, APartOnAWorkerRunsTheRegisteredKernelOverItsRange)
{
    AgentRig rig;
    const OperationID op(21);
    rig.kernels->register_part_kernel(op, tripling_part_kernel());
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.run(K_MASTER, part_dispatch_of(1, op, 31, 0, 3), 1);
    rig.run(K_MASTER, part_dispatch_of(2, op, 32, 3, K_PART_EXTENT), 2);
    rig.run(K_MASTER, part_dispatch_of(3, op, 33, 0, K_PART_EXTENT), 3);

    ASSERT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    ASSERT_EQ(rig.result(1).status, Wire::TaskResultStatus::Succeeded);
    ASSERT_EQ(rig.result(2).status, Wire::TaskResultStatus::Succeeded);
    const std::vector<std::uint32_t> low = output_words_of(rig, 1);
    const std::vector<std::uint32_t> high = output_words_of(rig, 2);
    std::vector<std::uint32_t> stitched(low.begin(), low.begin() + 3);
    stitched.insert(stitched.end(), high.begin() + 3, high.end());
    const std::vector<std::uint32_t> expected = {tripled(0), tripled(1), tripled(2), tripled(3),
                                                 tripled(4), tripled(5), tripled(6), tripled(7)};
    EXPECT_EQ(stitched, expected);
    EXPECT_EQ(output_words_of(rig, 3), expected);
}

/** @brief Tests that a part streams back only the bytes of its runs, each chunk at its offset, the last one flagged. */
TEST(Medium_DispatchExecutorTest, APartSendsOnlyTheBytesOfItsRuns)
{
    AgentRig rig;
    const OperationID op(24);
    rig.kernels->register_part_kernel(op, tripling_part_kernel());
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.run(K_MASTER, part_dispatch_of(1, op, 35, 2, 5), 1);

    ASSERT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    std::uint64_t first = K_PART_EXTENT * sizeof(std::uint32_t);
    std::uint64_t end = 0;
    std::uint64_t sent = 0;
    bool last_flagged = false;
    for (const RecordedFrame& frame : rig.master.frames_of(MessageType::BufferChunk))
    {
        const Wire::BufferChunkMessage chunk = decode<Wire::BufferChunkMessage>(frame);
        first = std::min<std::uint64_t>(first, chunk.offset);
        end = std::max<std::uint64_t>(end, chunk.offset + chunk.data.size());
        sent += chunk.data.size();
        last_flagged = (frame.flags & Wire::K_FRAME_FLAG_LAST_CHUNK) != 0;
    }
    EXPECT_EQ(first, 2 * sizeof(std::uint32_t));
    EXPECT_EQ(end, 5 * sizeof(std::uint32_t));
    EXPECT_EQ(sent, 3 * sizeof(std::uint32_t));
    EXPECT_TRUE(last_flagged);
    const std::vector<std::uint32_t> words = output_words_of(rig, 1);
    EXPECT_EQ(words[2], tripled(2));
    EXPECT_EQ(words[4], tripled(4));
}

/**
 * @brief Tests that a part that updates an operand starts from the master's words each time it is
 *        sent.
 */
TEST(Medium_DispatchExecutorTest,
     Regression_APartThatUpdatesAnOperandNeverStartsFromAnEarlierPartsWords)
{
    AgentRig rig;
    const OperationID op(31);
    rig.kernels->register_part_kernel(op, incrementing_part_kernel());
    rig.start();
    rig.register_master(K_MASTER, 7);
    Wire::TaskDispatchMessage part = part_dispatch_of(1, op, 36, 2, 5);
    part.inputs = {part.outputs.front()};
    const std::vector<std::byte> bytes = counting_bytes(K_PART_EXTENT * sizeof(std::uint32_t), 1);
    std::vector<std::uint32_t> old(K_PART_EXTENT);
    std::memcpy(old.data(), bytes.data(), bytes.size());

    run_pulling_part(rig, part, 1, bytes);
    part.task_id = 2;
    run_pulling_part(rig, part, 2, bytes);

    const std::vector<std::uint32_t> expected = {0, 0, old[2] + 1, old[3] + 1, old[4] + 1, 0, 0, 0};
    EXPECT_EQ(output_words_of(rig, 1), expected);
    EXPECT_EQ(output_words_of(rig, 2), expected);
}

/** @brief Tests that a part of an operation the worker has no part kernel for reaches the master as PartUnsupported. */
TEST(Medium_DispatchExecutorTest, APartOfAnUnregisteredOperationIsRefused)
{
    std::atomic<int> calls{0};
    AgentRig rig;
    const OperationID op(22);
    rig.kernels->register_kernel(op, counting_kernel(calls));
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.run(K_MASTER, part_dispatch_of(1, op, 34, 0, 4), 1);

    EXPECT_EQ(rig.result(0).status, Wire::TaskResultStatus::PartUnsupported);
    EXPECT_EQ(calls.load(), 0);
}

/** @brief Tests that a dispatch with no range runs the operation's whole kernel, not its part kernel. */
TEST(Medium_DispatchExecutorTest, AWholeDispatchRunsTheWholeKernel)
{
    std::atomic<int> whole_calls{0};
    std::atomic<int> part_calls{0};
    AgentRig rig;
    const OperationID op(23);
    rig.kernels->register_kernel(op, counting_kernel(whole_calls));
    rig.kernels->register_part_kernel(op, [&part_calls](const SplitPart&, span<const std::uint64_t>, sycl::queue&,
                                                         span<const sycl::event>, BoundOperands)
    {
        ++part_calls;
        return sycl::event();
    });
    rig.start();
    rig.register_master(K_MASTER, 7);

    rig.run(K_MASTER, dispatch_of(1, op, {}, {}), 1);

    EXPECT_EQ(rig.result(0).status, Wire::TaskResultStatus::Succeeded);
    EXPECT_EQ(whole_calls.load(), 1);
    EXPECT_EQ(part_calls.load(), 0);
}
