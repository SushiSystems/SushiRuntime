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
 * @brief Tests WorkerPartRunner: what it reaches and how it hands back a part it cannot send.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/part_sink.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/offload_coordination/worker_part_runner.hpp>

#include "support/shared_buffer_rig.hpp"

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

            std::size_t completed = 0;          /**< Parts that ended on a worker. */
            std::vector<std::size_t> reruns;    /**< Parts handed back, by index. */
    };

    /** @brief Holds the bricks a runner sends through, with a master endpoint that never starts. */
    class RunnerRig
    {
        public:
            RunnerRig()
                : directory_(span<const std::uint8_t>(secret_.data(), secret_.size()),
                             std::make_shared<LeastLoadedOffloadPolicy>(512)),
                  exchange_(buffers_.buffers(), 4096),
                  transport_(InProcessTransport::make_master(fabric_)),
                  runner_(buffers_.buffers(), exchange_, directory_, pending_, *transport_)
            {
                runner_.bind(sink_);
            }

            WorkerPartRunner& runner() noexcept { return runner_; }
            RecordingPartSink& sink() noexcept { return sink_; }
            PendingTasks& pending() noexcept { return pending_; }

        private:
            std::vector<std::uint8_t> secret_ = std::vector<std::uint8_t>(32, 1);
            TestSupport::SharedBufferRig buffers_;
            WorkerDirectory directory_;
            BufferExchange exchange_;
            PendingTasks pending_;
            InProcessFabric fabric_;
            std::shared_ptr<InProcessTransport> transport_;
            RecordingPartSink sink_;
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
} // namespace
