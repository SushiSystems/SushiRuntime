/**************************************************************************/
/* test_tcp_faults.cpp                                                    */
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
 * @file test_tcp_faults.cpp
 * @brief Tests a master and a worker over loopback TCP while the link between them is faulted.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/memory/usm_request.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/device_probe/device_probe.hpp>
#include <SushiRuntime/link_security/worker_handshake.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/cluster_load/in_memory_offload_policy.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/shared_secret.hpp>
#include <SushiRuntime/distributed/tcp_transport.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>

#include "foreign_bytes.hpp"
#include "frame_tamperer.hpp"
#include "impostor_messages.hpp"
#include "raw_peer.hpp"
#include "support/borrowed_allocation.hpp"
#include "tamper_order.hpp"
#include "tcp_fault_proxy.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Literals;

namespace
{
    /** @brief Names the proxy's fault vocabulary without its namespace. */
    using Distributed::Test::Fault;

    /** @brief Names the proxy's two directions without their namespace. */
    using Distributed::Test::FlowDirection;

    /** @brief Names a frame read off a bare socket without its namespace. */
    using Distributed::Test::RawFrame;

    /** @brief Names a peer the test plays over a bare socket without its namespace. */
    using Distributed::Test::RawPeer;

    /** @brief Names what a relay does to a frame without its namespace. */
    using Distributed::Test::Tampering;

    /** @brief Names the order a test gives a relay without its namespace. */
    using Distributed::Test::TamperOrder;

    /** @brief Names the proxy without its namespace. */
    using Distributed::Test::TCPFaultProxy;

    /** @brief Bounds every wait on a condition, so a broken layer fails a test and hangs none. */
    constexpr std::chrono::seconds K_WAIT{60};

    /** @brief Holds the pause between two reads of a counter that eventually() waits on. */
    constexpr std::chrono::milliseconds K_POLL{2};

    /** @brief Holds the bytes of one kibibyte. */
    constexpr std::size_t K_KIBIBYTE = 1024;

    /** @brief Holds the bytes of one mebibyte. */
    constexpr std::size_t K_MEBIBYTE = 1024 * K_KIBIBYTE;

    /** @brief Names the one operation the worker of this file has a kernel for. */
    constexpr OperationID K_MASK_OPERATION = "tcp_faults.mask"_op;

    /** @brief Holds the value the kernel and the local fallback combine every byte with. */
    constexpr std::byte K_MASK{0x5a};

    /**
     * @brief Waits until a predicate holds, reading it every K_POLL.
     * @return False when K_WAIT passed first.
     */
    template <typename Predicate>
    [[nodiscard]] bool eventually(Predicate is_reached)
    {
        const std::chrono::steady_clock::time_point limit =
            std::chrono::steady_clock::now() + K_WAIT;
        while (!is_reached())
        {
            if (std::chrono::steady_clock::now() >= limit)
                return false;
            std::this_thread::sleep_for(K_POLL);
        }
        return true;
    }

    /** @brief Returns the byte the tests write at an offset of an input buffer. */
    [[nodiscard]] constexpr std::byte pattern_at(std::size_t offset) noexcept
    {
        return static_cast<std::byte>((offset * 31u + 7u) & 0xffu);
    }

    /** @brief Writes each of @p count input bytes, combined with K_MASK, to the output. */
    void apply_mask(const std::byte* input, std::byte* output, std::size_t count) noexcept
    {
        for (std::size_t offset = 0; offset < count; ++offset)
            output[offset] = input[offset] ^ K_MASK;
    }

    /** @brief Counts where the mask ran. */
    struct RunCounters
    {
        std::atomic<int> worker{0}; /**< Runs of the kernel on the worker. */
        std::atomic<int> local{0};  /**< Runs of the fallback on the master. */
    };

    /** @brief Owns shared USM of the master's allocator, so its release reaches the cluster. */
    class SharedBytes final
    {
        public:
            /** @brief Allocates @p size bytes on device 0. */
            SharedBytes(Internal::Memory::USMAllocator& memory, std::size_t size)
                : memory_(memory), size_(size),
                  data_(static_cast<std::byte*>(memory.allocate(
                      Internal::Memory::USMRequest{Internal::Memory::USMKind::Shared, size, 0, 0})))
            {

            }

            /** @brief Releases the bytes. */
            ~SharedBytes()
            {
                memory_.release(data_, 0);
            }

            SharedBytes(const SharedBytes&) = delete;
            SharedBytes& operator=(const SharedBytes&) = delete;
            SharedBytes(SharedBytes&&) = delete;
            SharedBytes& operator=(SharedBytes&&) = delete;

            /** @brief Returns the address. */
            [[nodiscard]] std::byte* data() const noexcept
            {
                return data_;
            }

            /** @brief Returns the number of bytes. */
            [[nodiscard]] std::size_t size() const noexcept
            {
                return size_;
            }

        private:
            /** @brief The allocator the bytes came from. */
            Internal::Memory::USMAllocator& memory_;

            /** @brief The number of bytes. */
            std::size_t size_;

            /** @brief The address. */
            std::byte* data_;
    };

    /** @brief Names the two buffers of one mask task; the fixture owns them. */
    struct MaskTask
    {
        SharedBytes* input = nullptr;  /**< Holds the pattern. */
        SharedBytes* output = nullptr; /**< Receives the masked head of the input. */
    };

    /** @brief Returns a secret of 32 equal bytes. */
    [[nodiscard]] SharedSecret make_secret(std::uint8_t value)
    {
        std::array<std::uint8_t, SharedSecret::K_MINIMUM_BYTES> bytes{};
        bytes.fill(value);
        return SharedSecret::from_bytes(span<const std::uint8_t>(bytes.data(), bytes.size()))
            .value();
    }

    /** @brief Returns the transport options of a master with the secret @p value names. */
    [[nodiscard]] TCPMasterOptions sealed_master(std::uint8_t value)
    {
        TCPMasterOptions options;
        options.secret = make_secret(value);
        return options;
    }

    /** @brief Returns worker transport options that retry within 50 ms of a loss. */
    [[nodiscard]] TCPWorkerOptions quick_reconnect(SharedSecret secret = SharedSecret())
    {
        TCPWorkerOptions options;
        options.secret = std::move(secret);
        options.backoff_initial = std::chrono::milliseconds(10);
        options.backoff_ceiling = std::chrono::milliseconds(50);
        return options;
    }

    /**
     * @brief Runs a master, a worker and a fault proxy in one process, over loopback TCP.
     *
     * The master is a Cluster on a Runtime; the worker is a WorkerAgent on a second
     * runtime with one kernel. Each test is skipped on a machine with no SYCL device.
     */
    class Medium_DistributedTcpFaultsTest : public ::testing::Test
    {
        protected:
            /** @brief Builds the master's runtime. */
            void SetUp() override
            {
                if (!SushiRuntime::Test::has_any_sycl_device())
                    GTEST_SKIP() << "SYCL reports no device.";

                master_runtime_.emplace(Runtime::create().value());
            }

            /** @brief Stops the worker, the master and the proxy, then frees the buffers. */
            void TearDown() override
            {
                if (agent_)
                    agent_->stop();
                if (cluster_)
                    cluster_->detach();
                proxy_.reset();

                // A detached master has returned its tasks, so a run left over ends here.
                if (run_.valid())
                    run_.wait();
                borrows_.clear();
                buffers_.clear();
            }

            /** @brief Attaches a master that listens on a free loopback port. */
            void start_master(ClusterOptions options = ClusterOptions(),
                              TCPMasterOptions transport = TCPMasterOptions())
            {
                options.policy = std::make_shared<InMemoryOffloadPolicy>();
                master_transport_ = TCPTransport::make_master(std::move(transport));
                cluster_.emplace(
                    Cluster::attach(*master_runtime_, master_transport_, std::move(options))
                        .value());
            }

            /** @brief Returns the port the master bound; valid after start_master(). */
            [[nodiscard]] Endpoint master_endpoint() const
            {
                return master_transport_->local_endpoint();
            }

            /** @brief Starts a proxy in front of the master; an empty factory edits no byte. */
            void start_proxy(Distributed::Test::StreamEditorFactory make_editor = nullptr)
            {
                proxy_ = std::make_unique<TCPFaultProxy>(master_endpoint(),
                                                         std::move(make_editor));
                ASSERT_TRUE(proxy_->started().is_ok()) << describe(proxy_->started());
            }

            /**
             * @brief Starts a worker with the mask kernel that connects to @p target.
             * @param target The master's endpoint, or the proxy's.
             */
            void start_worker(const Endpoint& target,
                              WorkerAgentOptions options = WorkerAgentOptions(),
                              TCPWorkerOptions transport = quick_reconnect())
            {
                if (!worker_runtime_)
                    worker_runtime_.emplace(Runtime::create().value());

                RunCounters* const runs = &runs_;
                sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
                kernels->register_host_kernel(
                    K_MASK_OPERATION,
                    [runs](span<const BufferView> inputs, span<const BufferView> outputs,
                           const NodeOptions& /*options*/)
                    {
                        apply_mask(inputs[0].as<const std::byte>(), outputs[0].as<std::byte>(),
                                   outputs[0].size_bytes);
                        runs->worker.fetch_add(1);
                    });

                options.name = "tcp-faults-worker";
                agent_ = std::make_unique<WorkerAgent>(
                    *worker_runtime_, TCPTransport::make_worker(target, std::move(transport)),
                    kernels, std::move(options));
                const TransportResult started = agent_->start();
                ASSERT_TRUE(started.is_ok()) << started.message;
            }

            /** @brief Returns whether the master counted @p count peers closed for a bad frame. */
            [[nodiscard]] bool malformed_peers_reach(std::uint64_t count)
            {
                return eventually([&]
                {
                    return cluster_->statistics().peers_closed_malformed == count;
                });
            }

            /** @brief Returns whether one worker registered with the master within K_WAIT. */
            [[nodiscard]] bool worker_registered()
            {
                return cluster_->wait_for_workers(1, K_WAIT);
            }

            /**
             * @brief Allocates and shares the buffers of one mask task and fills the input.
             * @param output_bytes At most @p input_bytes.
             */
            [[nodiscard]] MaskTask make_mask_task(std::size_t input_bytes,
                                                  std::size_t output_bytes)
            {
                MaskTask task;
                task.input = &add_buffer(input_bytes);
                task.output = &add_buffer(output_bytes);
                for (std::size_t offset = 0; offset < input_bytes; ++offset)
                    task.input->data()[offset] = pattern_at(offset);
                for (std::size_t offset = 0; offset < output_bytes; ++offset)
                    task.output->data()[offset] = std::byte{0};
                return task;
            }

            /**
             * @brief Starts a graph with the mask task on another thread.
             * @param beside Work of a second node that names no operation; empty adds none.
             */
            void launch(const MaskTask& task, std::function<void()> beside = nullptr)
            {
                Runtime* const runtime = &*master_runtime_;
                RunCounters* const runs = &runs_;
                run_ = std::async(std::launch::async,
                                  [runtime, runs, task, beside = std::move(beside)]
                {
                    const std::byte* const input = task.input->data();
                    std::byte* const output = task.output->data();
                    const std::size_t count = task.output->size();

                    NodeOptions options;
                    options.name = "tcp_faults_mask";
                    options.operation = K_MASK_OPERATION;

                    auto graph = runtime->graph();
                    graph.add_task(
                        Reads(graph.recorder()
                                  .borrowed_region(task.input->data(), task.input->size())
                                  .value()),
                        Writes(graph.recorder()
                                   .borrowed_region(task.output->data(), task.output->size())
                                   .value()),
                        [runs, input, output, count](
                            sycl::queue& queue,
                            const std::vector<sycl::event>& /*dependencies*/) -> sycl::event
                        {
                            return queue.submit([&](sycl::handler& handler)
                            {
                                SushiRuntime::Detail::enqueue_host_task(handler, [=]
                                {
                                    apply_mask(input, output, count);
                                    runs->local.fetch_add(1);
                                });
                            });
                        }, options);
                    if (beside)
                        graph.add_host(beside);

                    graph.run().value();
                });
            }

            /** @brief Waits for the launched graph; false when it did not end within K_WAIT. */
            [[nodiscard]] bool finish_run()
            {
                if (run_.wait_for(K_WAIT) != std::future_status::ready)
                    return false;
                run_.get();
                return true;
            }

            /** @brief Returns whether the output holds the masked head of the input. */
            [[nodiscard]] static bool is_masked(const MaskTask& task)
            {
                for (std::size_t offset = 0; offset < task.output->size(); ++offset)
                    if (task.output->data()[offset] != (pattern_at(offset) ^ K_MASK))
                        return false;
                return true;
            }

            /** @brief Runs one mask task to the end and returns whether its output is right. */
            [[nodiscard]] bool run_mask_task(std::size_t input_bytes, std::size_t output_bytes)
            {
                const MaskTask task = make_mask_task(input_bytes, output_bytes);
                launch(task);
                return finish_run() && is_masked(task);
            }

            /// @brief The master's runtime; declared first, so it is destroyed last.
            std::optional<Runtime> master_runtime_;

            /// @brief The worker's runtime; built by the first start_worker().
            std::optional<Runtime> worker_runtime_;

            /// @brief Where the mask ran.
            RunCounters runs_;

            /// @brief The buffers of every mask task, released in TearDown().
            std::vector<std::unique_ptr<SharedBytes>> buffers_;

            /// @brief The borrows that give the buffers their handles; dropped before the buffers.
            std::vector<std::unique_ptr<TestSupport::BorrowedAllocation>> borrows_;

            /// @brief The master's transport, kept to read the bound port.
            std::shared_ptr<TCPTransport> master_transport_;

            /// @brief The handle of the attached master.
            std::optional<Cluster> cluster_;

            /// @brief The proxy between the worker and the master, when a test uses one.
            std::unique_ptr<TCPFaultProxy> proxy_;

            /// @brief The worker.
            std::unique_ptr<WorkerAgent> agent_;

            /// @brief The graph started by launch().
            std::future<void> run_;

        private:
            /** @brief Allocates a buffer the fixture owns and shares it with the master. */
            SharedBytes& add_buffer(std::size_t size)
            {
                Internal::Memory::USMAllocator& memory =
                    SushiRuntime::Internal::ContextAccess::context(*master_runtime_).memory();
                buffers_.push_back(std::make_unique<SharedBytes>(memory, size));
                SharedBytes& buffer = *buffers_.back();
                borrows_.push_back(std::make_unique<TestSupport::BorrowedAllocation>(
                    *master_runtime_, buffer.data(), buffer.size()));
                cluster_->share(borrows_.back()->handle(), buffer.size());
                return buffer;
            }
    };

    /** @brief Tests that a connection that never says HELLO is closed and keeps no worker out. */
    TEST_F(Medium_DistributedTcpFaultsTest, StrayConnectionTakesNoSlot)
    {
        TCPMasterOptions transport;
        transport.handshake_timeout = std::chrono::milliseconds(500);
        start_master(ClusterOptions(), std::move(transport));

        RawPeer stray(master_endpoint());
        ASSERT_TRUE(stray.is_open());
        ASSERT_NO_FATAL_FAILURE(start_worker(master_endpoint()));
        ASSERT_TRUE(worker_registered());

        EXPECT_TRUE(stray.is_closed_unanswered());

        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.alive_workers, 1u);
        EXPECT_EQ(statistics.workers.size(), 1u);
        EXPECT_EQ(statistics.peers_lost, 0u);
        EXPECT_EQ(statistics.handshake_rejected_auth, 0u);
    }

    /** @brief Tests that bytes that open no frame leave the master up. */
    TEST_F(Medium_DistributedTcpFaultsTest, GarbageBytesClosedMasterLives)
    {
        start_master();
        RawPeer peer(master_endpoint());

        ASSERT_TRUE(peer.write(Distributed::Test::bytes_of_no_frame()));
        EXPECT_TRUE(peer.is_closed_unanswered());

        ASSERT_NO_FATAL_FAILURE(start_worker(master_endpoint()));
        ASSERT_TRUE(worker_registered());
        EXPECT_TRUE(run_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE));
        EXPECT_EQ(runs_.worker.load(), 1);
        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.handshake_rejected_version, 0u);
        EXPECT_EQ(statistics.peers_closed_malformed, 0u);
        EXPECT_EQ(statistics.completed_remote, 1u);
    }

    /** @brief Tests that a frame of protocol version 1, a length and a type byte, is refused. */
    TEST_F(Medium_DistributedTcpFaultsTest, V1FrameRejected)
    {
        start_master();
        RawPeer peer(master_endpoint());
        const std::vector<std::byte> version_one_hello = {
            std::byte{0x07}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x01},
            std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00},
            std::byte{0x00}, std::byte{0x00}};

        ASSERT_TRUE(peer.write(version_one_hello));
        EXPECT_TRUE(peer.is_closed_unanswered());

        EXPECT_EQ(cluster_->statistics().handshake_rejected_version, 0u);
        EXPECT_EQ(cluster_->alive_workers(), 0u);
        ASSERT_NO_FATAL_FAILURE(start_worker(master_endpoint()));
        EXPECT_TRUE(worker_registered());
    }

    /** @brief Tests that a peer that announces more than 1 MiB is closed, not the process. */
    TEST_F(Medium_DistributedTcpFaultsTest, OversizedLengthClosesPeerNotProcess)
    {
        start_master();
        RawPeer peer(master_endpoint());
        WorkerHandshake handshake(span<const std::uint8_t>{});
        ASSERT_TRUE(peer.prove(handshake));
        std::vector<std::byte> header;
        Wire::append_frame_header(Wire::FrameHeader{Wire::K_PROTOCOL_VERSION, MessageType::Register,
                                                    0, Wire::K_MAX_FRAME_PAYLOAD + 1},
                                  header);

        ASSERT_TRUE(peer.write(header));
        EXPECT_TRUE(peer.is_closed_unanswered());

        EXPECT_TRUE(malformed_peers_reach(1));
        ASSERT_NO_FATAL_FAILURE(start_worker(master_endpoint()));
        ASSERT_TRUE(worker_registered());
        EXPECT_TRUE(run_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE));
        EXPECT_EQ(runs_.worker.load(), 1);
        EXPECT_EQ(cluster_->statistics().peers_closed_malformed, 1u);
    }

    /** @brief Tests that a worker holding another secret ends with RejectedAuthentication. */
    TEST_F(Medium_DistributedTcpFaultsTest, AWorkerWithAnotherSecretEndsRejected)
    {
        start_master(ClusterOptions(), sealed_master(0x11));

        ASSERT_NO_FATAL_FAILURE(start_worker(master_endpoint(), WorkerAgentOptions(),
                                             quick_reconnect(make_secret(0x22))));
        EXPECT_EQ(agent_->wait_for_end(K_WAIT), WorkerEnd::RejectedAuthentication);
        agent_->stop();
    }

    /** @brief Tests that a raw peer with a wrong proof is closed, counted and takes no slot. */
    TEST_F(Medium_DistributedTcpFaultsTest, WrongProofClosesTheConnectionAndIsCounted)
    {
        start_master(ClusterOptions(), sealed_master(0x11));
        RawPeer impostor(master_endpoint());
        ASSERT_TRUE(impostor.send(Distributed::Test::impostor_hello()));
        const std::optional<RawFrame> answer = impostor.read_frame();
        ASSERT_TRUE(answer.has_value());
        ASSERT_EQ(answer->type, MessageType::Challenge);

        ASSERT_TRUE(impostor.send(Wire::ProofMessage()));
        EXPECT_TRUE(impostor.is_closed_unanswered());

        EXPECT_TRUE(eventually(
            [&] { return cluster_->statistics().handshake_rejected_auth == 1; }));
        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.alive_workers, 0u);
        EXPECT_TRUE(statistics.workers.empty());
    }

    /** @brief Tests that each connection of another protocol version is told so and counted. */
    TEST_F(Medium_DistributedTcpFaultsTest, EachConnectionOfAnotherVersionIsToldSoAndCounted)
    {
        const std::vector<std::byte> hello =
            Distributed::Test::frame_of_version(2, MessageType::Hello, 100);
        start_master();
        RawPeer first(master_endpoint());
        RawPeer second(master_endpoint());

        ASSERT_TRUE(first.write(hello));
        ASSERT_TRUE(second.write(hello));

        const std::optional<RawFrame> first_answer = first.read_frame();
        const std::optional<RawFrame> second_answer = second.read_frame();
        ASSERT_TRUE(first_answer.has_value());
        ASSERT_TRUE(second_answer.has_value());
        EXPECT_EQ(first_answer->type, MessageType::Reject);
        EXPECT_EQ(second_answer->type, MessageType::Reject);
        EXPECT_TRUE(eventually(
            [&] { return cluster_->statistics().handshake_rejected_version == 2; }));
    }

    /** @brief Names a frame that a relay between the two ends spoils, and how. */
    struct SpoiledFrame
    {
        const char* name;        /**< The row's name. */
        FlowDirection direction; /**< Which end sent the frame. */
        Tampering tampering;     /**< What the relay does to it. */
    };

    /** @brief Runs a master and a worker with one secret and a relay between them. */
    class Medium_DistributedTcpRelayTest : public Medium_DistributedTcpFaultsTest,
                                           public ::testing::WithParamInterface<SpoiledFrame>
    {
        protected:
            /** @brief Starts a relay that spoils a frame of the row's direction once ordered to. */
            void start_relay()
            {
                start_proxy(
                    [order = order_, spoiled = GetParam().direction](FlowDirection direction)
                        -> std::unique_ptr<Distributed::Test::StreamEditor>
                    {
                        if (direction != spoiled)
                            return nullptr;
                        return std::make_unique<Distributed::Test::FrameTamperer>(order);
                    });
            }

            /// @brief The order the test gives the relay, which every connection shares.
            std::shared_ptr<TamperOrder> order_ = std::make_shared<TamperOrder>();
    };

    /** @brief Tests that a spoiled frame ends the connection and the worker registers again. */
    TEST_P(Medium_DistributedTcpRelayTest, ASpoiledFrameEndsTheLinkAndTheWorkerRegistersAgain)
    {
        start_master(ClusterOptions(), sealed_master(0x11));
        ASSERT_NO_FATAL_FAILURE(start_relay());
        WorkerAgentOptions worker;
        worker.heartbeat_interval = std::chrono::milliseconds(50);
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint(), std::move(worker),
                                             quick_reconnect(make_secret(0x11))));
        ASSERT_TRUE(eventually([&] { return agent_->statistics().registrations == 1; }));

        order_->give(GetParam().tampering);

        EXPECT_TRUE(eventually([&] { return agent_->statistics().registrations == 2; }));
        EXPECT_TRUE(eventually([&] { return cluster_->statistics().peers_lost == 1; }));
        EXPECT_EQ(agent_->statistics().reconnects, 1u);
        EXPECT_TRUE(run_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE));
        EXPECT_EQ(runs_.worker.load(), 1);
        EXPECT_EQ(cluster_->statistics().peers_closed_malformed,
                  GetParam().direction == FlowDirection::WorkerToMaster ? 1u : 0u);
    }

    INSTANTIATE_TEST_SUITE_P(
        Frames, Medium_DistributedTcpRelayTest,
        ::testing::Values(
            SpoiledFrame{"WorkerFrameChanged", FlowDirection::WorkerToMaster, Tampering::Change},
            SpoiledFrame{"WorkerFrameDropped", FlowDirection::WorkerToMaster, Tampering::Drop},
            SpoiledFrame{"WorkerFrameRepeated", FlowDirection::WorkerToMaster, Tampering::Repeat},
            SpoiledFrame{"MasterFrameChanged", FlowDirection::MasterToWorker, Tampering::Change},
            SpoiledFrame{"MasterFrameDropped", FlowDirection::MasterToWorker, Tampering::Drop},
            SpoiledFrame{"MasterFrameRepeated", FlowDirection::MasterToWorker, Tampering::Repeat}),
        [](const ::testing::TestParamInfo<SpoiledFrame>& row)
        {
            return std::string(row.param.name);
        });

    /** @brief Tests that a worker outlives its master and registers with the one that follows. */
    TEST_F(Medium_DistributedTcpFaultsTest, MasterKilledWorkerSurvivesAndReconnects)
    {
        start_master();
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint()));
        ASSERT_TRUE(worker_registered());
        ASSERT_TRUE(run_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE));

        proxy_->set_fault(Fault::cut());
        cluster_->detach();
        start_master();
        proxy_->retarget(master_endpoint());
        proxy_->set_fault(Fault::pass());

        ASSERT_TRUE(worker_registered());
        EXPECT_TRUE(eventually([&] { return agent_->statistics().reconnects >= 1; }));
        EXPECT_EQ(agent_->wait_for_end(std::chrono::milliseconds(0)), WorkerEnd::Running);
        EXPECT_TRUE(run_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE));
        EXPECT_EQ(runs_.worker.load(), 2);
        EXPECT_EQ(runs_.local.load(), 0);
    }

    /** @brief Tests that a task whose input is cut in the middle of a chunk finishes locally. */
    TEST_F(Medium_DistributedTcpFaultsTest, WorkerCutMidChunkTaskFinishesLocally)
    {
        constexpr std::uint64_t K_BYTES_BEFORE_THE_CUT = 100000;
        ClusterOptions options;
        options.chunk_bytes = static_cast<std::uint32_t>(64 * K_KIBIBYTE);
        start_master(std::move(options));
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        TCPWorkerOptions transport = quick_reconnect();
        transport.reconnect = false;
        ASSERT_NO_FATAL_FAILURE(
            start_worker(proxy_->endpoint(), WorkerAgentOptions(), std::move(transport)));
        ASSERT_TRUE(worker_registered());
        const MaskTask task = make_mask_task(K_MEBIBYTE, 4 * K_KIBIBYTE);

        proxy_->set_fault(FlowDirection::MasterToWorker,
                          Fault::truncate_after(K_BYTES_BEFORE_THE_CUT));
        launch(task);

        ASSERT_TRUE(finish_run());
        EXPECT_TRUE(is_masked(task));
        EXPECT_EQ(runs_.worker.load(), 0);
        EXPECT_EQ(runs_.local.load(), 1);

        // Both counters rise before the node goes back, so a finished run already shows them.
        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.peers_lost, 1u);
        EXPECT_EQ(statistics.redispatched, 1u);
        EXPECT_EQ(cluster_->offloaded(), 1u);
        EXPECT_EQ(cluster_->alive_workers(), 0u);
    }

    /** @brief Tests that a worker behind a silent link is reaped and registers again after it. */
    TEST_F(Medium_DistributedTcpFaultsTest, StalledLinkReapedThenWorkerRejoins)
    {
        ClusterOptions options;
        options.liveness_timeout = std::chrono::milliseconds(300);
        start_master(std::move(options));
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        WorkerAgentOptions worker;
        worker.heartbeat_interval = std::chrono::milliseconds(50);
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint(), std::move(worker)));
        ASSERT_TRUE(worker_registered());

        // The master counts the worker before its WELCOME arrives; the stall waits for the WELCOME.
        ASSERT_TRUE(eventually([&] { return agent_->statistics().registrations >= 1; }));

        proxy_->set_fault(Fault::stall());
        ASSERT_TRUE(eventually([&]
        {
            const ClusterStatistics statistics = cluster_->statistics();
            return statistics.peers_lost >= 1 && statistics.alive_workers == 0;
        }));
        cluster_->liveness_timeout(K_WAIT).value();
        proxy_->set_fault(Fault::pass());

        ASSERT_TRUE(worker_registered());
        EXPECT_TRUE(eventually([&] { return agent_->statistics().reconnects >= 1; }));
        EXPECT_TRUE(run_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE));
        EXPECT_EQ(runs_.worker.load(), 1);
    }

    /**
     * @brief Tests that a link stalled in the middle of a large transfer is lost when liveness
     *        closes it, not when the write idle timeout ends, and that its task finishes locally.
     */
    TEST_F(Medium_DistributedTcpFaultsTest, LinkStalledMidTransferLostAtLivenessClose)
    {
        // The writer must have waited longer than the connection's 1 s linger when liveness closes.
        constexpr std::chrono::milliseconds K_LIVENESS{2000};
        constexpr std::uint64_t K_BYTES_BEFORE_THE_STALL = K_MEBIBYTE;
        ClusterOptions options;
        options.liveness_timeout = K_LIVENESS;
        options.task_deadline = std::chrono::milliseconds(0);
        TCPMasterOptions master_transport;
        master_transport.write_idle_timeout = 10 * K_WAIT;
        start_master(std::move(options), std::move(master_transport));
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        WorkerAgentOptions worker;
        worker.heartbeat_interval = std::chrono::milliseconds(50);
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint(), std::move(worker)));
        ASSERT_TRUE(worker_registered());
        const MaskTask task = make_mask_task(32 * K_MEBIBYTE, 4 * K_KIBIBYTE);
        const std::uint64_t forwarded_before =
            proxy_->forwarded_bytes(FlowDirection::MasterToWorker);

        proxy_->set_fault(FlowDirection::MasterToWorker, Fault::throttle(8 * K_MEBIBYTE));
        launch(task);
        ASSERT_TRUE(eventually([&]
        {
            return proxy_->forwarded_bytes(FlowDirection::MasterToWorker) >=
                   forwarded_before + K_BYTES_BEFORE_THE_STALL;
        }));
        proxy_->set_fault(Fault::stall());

        // The master's writer waits in a socket write that would end 10 minutes from here.
        ASSERT_TRUE(eventually([&]
        {
            const ClusterStatistics statistics = cluster_->statistics();
            return statistics.peers_lost == 1 && statistics.redispatched == 1;
        })) << "the stalled peer was not lost when liveness closed it";
        ASSERT_TRUE(finish_run());
        EXPECT_TRUE(is_masked(task));
        EXPECT_EQ(runs_.worker.load(), 0);
        EXPECT_EQ(runs_.local.load(), 1);
        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.completed_remote, 0u);
        EXPECT_EQ(statistics.pending_tasks, 0u);
    }

    /** @brief Tests that 8 MiB at 4 MiB/s crosses under a 500 ms liveness timeout. */
    TEST_F(Medium_DistributedTcpFaultsTest, ThrottledTransferKeepsWorkerAlive)
    {
        constexpr std::chrono::milliseconds K_LIVENESS{500};
        ClusterOptions options;
        options.liveness_timeout = K_LIVENESS;
        start_master(std::move(options));
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        WorkerAgentOptions worker;
        worker.heartbeat_interval = std::chrono::milliseconds(50);
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint(), std::move(worker)));
        ASSERT_TRUE(worker_registered());
        const MaskTask task = make_mask_task(8 * K_MEBIBYTE, 4 * K_KIBIBYTE);

        proxy_->set_fault(FlowDirection::MasterToWorker, Fault::throttle(4 * K_MEBIBYTE));
        const std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
        launch(task);
        ASSERT_TRUE(finish_run());
        const std::chrono::steady_clock::duration elapsed =
            std::chrono::steady_clock::now() - started;

        EXPECT_GE(elapsed, 3 * K_LIVENESS);
        EXPECT_TRUE(is_masked(task));
        EXPECT_EQ(runs_.worker.load(), 1);
        EXPECT_EQ(runs_.local.load(), 0);
        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.peers_lost, 0u);
        EXPECT_EQ(statistics.redispatched, 0u);
        EXPECT_EQ(statistics.tasks_reaped_deadline, 0u);
        EXPECT_EQ(statistics.tasks_reaped_unacknowledged, 0u);
        EXPECT_EQ(statistics.tasks_reaped_lost_result, 0u);
        EXPECT_EQ(agent_->statistics().reconnects, 0u);
    }

    /** @brief Tests that 1 MiB crosses whole in both directions as 256 chunks of 4 KiB each. */
    TEST_F(Medium_DistributedTcpFaultsTest, ManyChunkBufferCrossesIntact)
    {
        ClusterOptions options;
        options.chunk_bytes = K_MINIMUM_CHUNK_BYTES;
        start_master(std::move(options));
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint()));
        ASSERT_TRUE(worker_registered());

        EXPECT_TRUE(run_mask_task(K_MEBIBYTE, K_MEBIBYTE));

        EXPECT_EQ(runs_.worker.load(), 1);
        EXPECT_EQ(runs_.local.load(), 0);
        const ClusterStatistics statistics = cluster_->statistics();
        EXPECT_EQ(statistics.completed_remote, 1u);
        EXPECT_EQ(statistics.chunks_sent, K_MEBIBYTE / K_MINIMUM_CHUNK_BYTES);
        EXPECT_EQ(statistics.chunks_received, K_MEBIBYTE / K_MINIMUM_CHUNK_BYTES);
        EXPECT_EQ(statistics.transfers_aborted, 0u);
        EXPECT_EQ(statistics.stale_writebacks, 0u);
    }

    /** @brief Tests that a dispatch to a silent link returns and a local node runs beside it. */
    TEST_F(Medium_DistributedTcpFaultsTest, DispatchReturnsWhilePeerStalled)
    {
        ClusterOptions options;
        options.liveness_timeout = K_WAIT;
        options.task_deadline = std::chrono::milliseconds(0);
        start_master(std::move(options));
        ASSERT_NO_FATAL_FAILURE(start_proxy());
        ASSERT_NO_FATAL_FAILURE(start_worker(proxy_->endpoint()));
        ASSERT_TRUE(worker_registered());
        const MaskTask task = make_mask_task(4 * K_KIBIBYTE, 4 * K_KIBIBYTE);
        std::promise<void> local_node;
        std::promise<void>* const local_node_ran = &local_node;
        std::future<void> local_node_done = local_node.get_future();

        proxy_->set_fault(Fault::stall());
        launch(task, [local_node_ran] { local_node_ran->set_value(); });

        EXPECT_EQ(local_node_done.wait_for(K_WAIT), std::future_status::ready);
        EXPECT_TRUE(eventually([&] { return cluster_->offloaded() == 1; }));
        EXPECT_EQ(cluster_->statistics().pending_tasks, 1u);
        EXPECT_EQ(runs_.worker.load(), 0);
        EXPECT_EQ(run_.wait_for(std::chrono::milliseconds(0)), std::future_status::timeout);

        proxy_->set_fault(Fault::pass());
        ASSERT_TRUE(finish_run());
        EXPECT_TRUE(is_masked(task));
        EXPECT_EQ(runs_.worker.load(), 1);
        EXPECT_EQ(runs_.local.load(), 0);
    }
} // namespace
