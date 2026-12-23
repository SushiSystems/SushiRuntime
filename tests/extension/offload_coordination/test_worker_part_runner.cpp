/**************************************************************************/
/* test_worker_part_runner.cpp                                            */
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
 * @file test_worker_part_runner.cpp
 * @brief Tests WorkerPartRunner: what it reaches, what it sends and how it hands back a part.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/operand_map.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/task/in_memory_offload_sink.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/part_sink.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/offload_coordination/device_pick.hpp>
#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/task_sender.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/offload_coordination/worker_part_runner.hpp>

#include "support/executor_fabric.hpp"
#include "support/registered_worker.hpp"
#include "support/shared_buffer_rig.hpp"
#include "support/worker_wire.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    using Internal::Graph::Node;

    /** @brief Names a worker no directory in this file registered. */
    constexpr std::uint32_t K_UNKNOWN_WORKER = 9;

    /** @brief Records each part handed back and each part completed. */
    class RecordingPartSink final : public Internal::Graph::PartSink
    {
        public:
            void complete_part(Node&) override
            {
                ++completed;
            }

            void rerun_part(Node& node, std::size_t part) override
            {
                reruns.push_back(part);
                node.release();
            }

            void fail_part(Node&, Error) override
            {
                ++failed;
            }

            std::size_t completed = 0;          /**< Parts that ended on a worker. */
            std::size_t failed = 0;             /**< Parts that ended their run with an error. */
            std::vector<std::size_t> reruns;    /**< Parts handed back, by index. */
    };

    /** @brief Holds the bricks a runner sends through, with a master endpoint that never starts. */
    class RunnerRig
    {
        public:
            RunnerRig()
                : exchange_(buffers_.buffers(), 4096),
                  transport_(InProcessTransport::make_master(fabric_)),
                  returned_(buffers_.buffers(), exchange_, directory_, held_),
                  sender_(pending_, exchange_, *transport_, clock_),
                  runner_(buffers_.buffers(), directory_, sender_, returned_)
            {
                runner_.bind(sink_);
            }

            WorkerPartRunner& runner() noexcept { return runner_; }
            RecordingPartSink& sink() noexcept { return sink_; }
            PendingTasks& pending() noexcept { return pending_; }

        private:
            TestSupport::SharedBufferRig buffers_;
            WorkerDirectory directory_;
            BufferExchange exchange_;
            PendingTasks pending_;
            HeldNodes held_;
            InProcessFabric fabric_;
            std::shared_ptr<InProcessTransport> transport_;
            ManualClock clock_;
            RecordingPartSink sink_;
            NodeReturn returned_;
            TaskSender sender_;
            WorkerPartRunner runner_;
    };

    /** @brief Returns a node cut into two parts, the second on @p worker's device. */
    sushi_ptr<Node> node_with_a_worker_part(std::uint32_t worker)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->declared_split = std::make_shared<NodeSplit>();
        auto placed = std::make_shared<Internal::Graph::PlacedSplit>();
        placed->parts.push_back({PartExecutor(LocalQueue{0}), SplitPart{0, 0, 4, 0, 2}});
        placed->parts.push_back({PartExecutor(WorkerDevice{worker, DeviceKey{}}), SplitPart{0, 4, 8, 1, 2}});
        node->placed_split = placed;
        return node;
    }

    TEST(Small_WorkerPartRunner, AQueueOfThisMachineIsNotReached)
    {
        RunnerRig rig;

        EXPECT_FALSE(rig.runner().reaches(PartExecutor(LocalQueue{0})).has_value());
        EXPECT_TRUE(rig.runner().reaches(PartExecutor(WorkerDevice{K_UNKNOWN_WORKER, DeviceKey{}})).has_value());
    }

    TEST(Small_WorkerPartRunner, APartForAWorkerThatTakesNoPartIsHandedBackAndNothingIsSent)
    {
        RunnerRig rig;
        const sushi_ptr<Node> node = node_with_a_worker_part(K_UNKNOWN_WORKER);
        node->split_progress.open();
        Internal::Graph::PartOrder order;
        order.executor = PartExecutor(WorkerDevice{K_UNKNOWN_WORKER, DeviceKey{}});
        order.part = SplitPart{0, 4, 8, 1, 2};
        order.node = node.get();

        const Result<Internal::Graph::PartStart> started = rig.runner().run(order);

        ASSERT_TRUE(started.has_value());
        EXPECT_EQ(started->event(), nullptr);
        EXPECT_EQ(rig.sink().reruns, std::vector<std::size_t>{1});
        EXPECT_EQ(rig.runner().sent(), 0u);
        EXPECT_EQ(rig.pending().size(), 0u);
        // The local event's share and the handed-back part's share are both still owed.
        EXPECT_FALSE(node->split_progress.arrive());
        EXPECT_TRUE(node->split_progress.arrive());
    }

    TEST(Small_WorkerPartRunner, AnOrderWithNoNodeIsRefused)
    {
        RunnerRig rig;
        Internal::Graph::PartOrder order;
        order.executor = PartExecutor(WorkerDevice{K_UNKNOWN_WORKER, DeviceKey{}});

        EXPECT_FALSE(rig.runner().run(order).has_value());
        EXPECT_TRUE(rig.sink().reruns.empty());
    }

    /** @brief Holds the bytes of each operand of a sent part: four rows of 16. */
    constexpr std::size_t K_OPERAND_BYTES = 64;

    /** @brief Holds the tasks and parts the registered worker takes at a time. */
    constexpr std::uint32_t K_WORKER_MAX_JOBS = 4;

    /** @brief Holds the rows a sent part covers: the last two of four. */
    constexpr SplitPart K_SENT_PART{0, 2, 4, 1, 2};

    /** @brief Returns the map of an operand cut by rows of 16 bytes. */
    OperandMap by_rows(std::uint32_t operand)
    {
        return OperandMap{operand, RangeMap{BandMap{0, 16}}};
    }

    /** @brief Runs a part on a registered worker and reads the dispatch that reaches it. */
    class Small_SentPart : public ::testing::Test
    {
        protected:
            /** @brief Connects a worker with one device and registers it. */
            void SetUp() override
            {
                fabric_.start_master();
                fabric_.start_worker_recording();
                worker_ = fabric_.master_peer();
                Wire::WorkerRegistration registration;
                registration.facts.name = "worker";
                registration.facts.devices.emplace_back();
                registration.facts.devices.back().key = K_DEVICE;
                registration.max_jobs = K_WORKER_MAX_JOBS;
                TestSupport::register_worker(directory_, worker_, std::move(registration),
                                             std::chrono::steady_clock::time_point());
                runner_.bind(sink_);
                returned_.bind(offload_sink_);
            }

            /** @brief Gives up the reference each part still out holds on its node. */
            void TearDown() override
            {
                std::vector<PendingTask> out;
                pending_.drain(out);
                for (const PendingTask& task : out)
                    task.node->release();
            }

            /** @brief Shares the memory of the operand at @p position. */
            BufferHandle share(std::size_t position)
            {
                return buffers_.share(operands_[position].data(), K_OPERAND_BYTES);
            }

            /**
             * @brief Sends the second of two parts of a node over the given operands.
             * @return The dispatch the worker received, or nothing when none arrived.
             */
            std::optional<Wire::TaskDispatchMessage> send(const std::vector<BufferHandle>& operands,
                                                          std::vector<OperandMap> reads,
                                                          std::vector<OperandMap> writes)
            {
                auto split = std::make_shared<NodeSplit>();
                split->extent = 4;
                split->reads = std::move(reads);
                split->writes = std::move(writes);
                node_->declared_split = std::move(split);
                auto placed = std::make_shared<Internal::Graph::PlacedSplit>();
                placed->parts.push_back({PartExecutor(LocalQueue{0}), SplitPart{0, 0, 2, 0, 2}});
                placed->parts.push_back({executor(), K_SENT_PART});
                node_->placed_split = std::move(placed);
                std::vector<Internal::Graph::KernelPointerSlot> slots(operands.size());
                for (std::size_t index = 0; index < operands.size(); ++index)
                    slots[index].handle = operands[index].id;
                node_->kernel_pointers_ = std::make_unique<Internal::Graph::KernelPointers>(
                    std::move(slots), buffers_.table().resolver());
                node_->split_progress.open();

                Internal::Graph::PartOrder order;
                order.executor = executor();
                order.part = K_SENT_PART;
                order.node = node_.get();
                EXPECT_TRUE(runner_.run(order).has_value());
                fabric_.settle();
                received_ = fabric_.worker_events().frames_of(MessageType::TaskDispatch);
                if (received_.empty())
                    return std::nullopt;
                return TestSupport::WorkerWire::decode<Wire::TaskDispatchMessage>(received_.back());
            }

            /** @brief Returns the tasks and parts the directory counts on the worker. */
            [[nodiscard]] std::uint32_t inflight() const
            {
                std::vector<WorkerSnapshot> workers;
                directory_.snapshot(std::chrono::steady_clock::time_point(), workers);
                EXPECT_EQ(workers.size(), 1u);
                return workers.empty() ? 0 : workers.front().inflight;
            }

            /** @brief Counts parts on the worker until it takes no more. */
            void take_every_slot()
            {
                while (pick_by_device(directory_, WorkerDevice{worker_.value, K_DEVICE}))
                {

                }
            }

            /** @brief Returns the worker's device as a part's placement names it. */
            [[nodiscard]] PartExecutor executor() const
            {
                return PartExecutor(WorkerDevice{worker_.value, K_DEVICE});
            }

            /** @brief Names the worker's one device. */
            static constexpr DeviceKey K_DEVICE{DeviceBackend::Host, HardwareIDKind::None, {}, 3};

            std::array<std::array<std::byte, K_OPERAND_BYTES>, 3> operands_{};
            TestSupport::SharedBufferRig buffers_;
            WorkerDirectory directory_;
            BufferExchange exchange_{buffers_.buffers(), 4096};
            PendingTasks pending_;
            HeldNodes held_;
            TestSupport::ExecutorFabric fabric_;
            RecordingPartSink sink_;
            Internal::Graph::InMemoryOffloadSink offload_sink_;
            NodeReturn returned_{buffers_.buffers(), exchange_, directory_, held_};
            TaskSender sender_{pending_, exchange_, *fabric_.master(), fabric_.clock()};
            WorkerPartRunner runner_{buffers_.buffers(), directory_, sender_, returned_};
            PeerID worker_;
            sushi_ptr<Node> node_ = make_sushi<Node>();
            std::vector<RecordedFrame> received_;
    };

    TEST_F(Small_SentPart, AWrittenOperandIsAnOutputAtItsPositionWithThePartsRuns)
    {
        const BufferHandle written = share(0);
        const BufferHandle read = share(1);

        const std::optional<Wire::TaskDispatchMessage> dispatch =
            send({written, read}, {by_rows(1)}, {by_rows(0)});

        ASSERT_TRUE(dispatch.has_value());
        EXPECT_EQ(dispatch->part_first, K_SENT_PART.begin);
        EXPECT_EQ(dispatch->part_last, K_SENT_PART.end);
        ASSERT_EQ(dispatch->outputs.size(), 1u);
        EXPECT_EQ(dispatch->outputs[0].id, written.id);
        ASSERT_EQ(dispatch->part_outputs.size(), 1u);
        EXPECT_EQ(dispatch->part_outputs[0].position, 0u);
        EXPECT_EQ(dispatch->part_outputs[0].runs, by_rows(0).map.region_of(K_SENT_PART));
        ASSERT_EQ(dispatch->inputs.size(), 1u);
        EXPECT_EQ(dispatch->inputs[0].id, read.id);
        EXPECT_EQ(runner_.sent(), 1u);
    }

    TEST_F(Small_SentPart, Regression_AnOperandThePartUpdatesIsAlsoItsLastInput)
    {
        const BufferHandle left = share(0);
        const BufferHandle updated = share(1);
        const BufferHandle right = share(2);

        const std::optional<Wire::TaskDispatchMessage> dispatch =
            send({left, updated, right}, {by_rows(0), by_rows(1), by_rows(2)}, {by_rows(1)});

        ASSERT_TRUE(dispatch.has_value());
        ASSERT_EQ(dispatch->outputs.size(), 1u);
        EXPECT_EQ(dispatch->outputs[0].id, updated.id);
        EXPECT_EQ(dispatch->part_outputs.at(0).position, 1u);
        ASSERT_EQ(dispatch->inputs.size(), 3u);
        EXPECT_EQ(dispatch->inputs[0].id, left.id);
        EXPECT_EQ(dispatch->inputs[1].id, right.id);
        EXPECT_EQ(dispatch->inputs[2].id, updated.id);
        EXPECT_EQ(dispatch->inputs[2].version, updated.version);
    }

    TEST_F(Small_SentPart, ABufferThePartAlsoReadsAsAnotherOperandIsNamedOnce)
    {
        const BufferHandle updated = share(0);

        const std::optional<Wire::TaskDispatchMessage> dispatch =
            send({updated, updated}, {by_rows(0), by_rows(1)}, {by_rows(0)});

        ASSERT_TRUE(dispatch.has_value());
        ASSERT_EQ(dispatch->inputs.size(), 1u);
        EXPECT_EQ(dispatch->inputs[0].id, updated.id);
    }

    TEST_F(Small_SentPart, APartOverABufferThatIsNotSharedIsHandedBack)
    {
        BufferHandle not_shared;
        not_shared.id = buffers_.handle_of(operands_[0].data());

        EXPECT_FALSE(send({not_shared}, {}, {by_rows(0)}).has_value());

        EXPECT_EQ(sink_.reruns, std::vector<std::size_t>{1});
        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(inflight(), 0u);
    }

    TEST_F(Small_SentPart, Regression_APartTakesASlotOfItsWorkerUntilItComesBack)
    {
        ASSERT_TRUE(send({share(0)}, {}, {by_rows(0)}).has_value());
        EXPECT_EQ(inflight(), 1u);

        std::vector<PendingTask> taken;
        pending_.drain(taken);
        returned_.resubmit(span<PendingTask>(taken.data(), taken.size()));

        EXPECT_EQ(sink_.reruns, std::vector<std::size_t>{1});
        EXPECT_EQ(inflight(), 0u);
    }

    TEST_F(Small_SentPart, Regression_APartForAWorkerWithNoFreeSlotIsHandedBack)
    {
        take_every_slot();

        EXPECT_FALSE(send({share(0)}, {}, {by_rows(0)}).has_value());

        EXPECT_EQ(sink_.reruns, std::vector<std::size_t>{1});
        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(inflight(), K_WORKER_MAX_JOBS);
    }

    TEST_F(Small_SentPart, APartThatDoesNotLeaveOffersTheHeldNodesAgain)
    {
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        ASSERT_EQ(held_.hold(*waiting, std::chrono::steady_clock::time_point::max(),
                             held_.releases()),
                  HoldStatus::Held);
        BufferHandle not_shared;
        not_shared.id = buffers_.handle_of(operands_[0].data());

        EXPECT_FALSE(send({not_shared}, {}, {by_rows(0)}).has_value());

        EXPECT_EQ(offload_sink_.resubmitted(), std::vector<Node*>{waiting.get()});
        EXPECT_EQ(held_.size(), 0u);
    }
} // namespace
