/**************************************************************************/
/* test_fold_node.cpp                                                     */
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
 * @file test_fold_node.cpp
 * @brief Tests that the bytes a split node's parts write on two devices reach its fold and its successors.
 * @see tests/engine/coherence/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/coherence/coherence_planner.hpp>
#include <SushiRuntime/coherence/fold_node.hpp>
#include <SushiRuntime/coherence/plan_splice.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/machine/split_join.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/memory/device_memory_space.hpp>
#include <SushiRuntime/memory/residency_directory.hpp>
#include <SushiRuntime/task/join_device.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/task/split_stage.hpp>

#include "support/fake_transfer_path.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;
using SushiRuntime::Internal::Graph::join_device_of;
using SushiRuntime::Internal::Graph::Node;
using SushiRuntime::Internal::Graph::PlacedSplit;
using SushiRuntime::Internal::Graph::PlacedSplitAccess;
using SushiRuntime::Internal::Graph::SplitDispatchPart;
using SushiRuntime::Internal::Graph::SplitStage;
using SushiRuntime::Internal::Memory::DeviceMemorySpace;
using SushiRuntime::Internal::Memory::DeviceMemorySpaceDescription;
using SushiRuntime::Internal::Memory::ElementLayout;
using SushiRuntime::Internal::Memory::MemorySpace;
using SushiRuntime::Internal::Memory::ResidencyDirectory;

namespace
{
    const MemorySpaceID K_DEVICE_0(1);
    const MemorySpaceID K_DEVICE_1(2);
    constexpr std::size_t K_BYTES = 64;
    constexpr std::size_t K_HALF = K_BYTES / 2;

    /** @brief Returns the space of device index @p device, as the tests number the spaces. */
    MemorySpaceID space_of_device(std::size_t device)
    {
        return MemorySpaceID(static_cast<std::uint32_t>(device + 1));
    }

    /** @brief Returns the space a part's queue of this machine writes into; a worker's part has none. */
    std::optional<MemorySpaceID> space_of_part(const Node&, const PartExecutor& executor)
    {
        if (const LocalQueue* local = executor.local())
            return space_of_device(local->index);
        return std::nullopt;
    }

    /** @brief Returns the space a part writes into, a worker's part landing on the device its node joins on. */
    std::optional<MemorySpaceID> space_of_part_joined(const Node& node, const PartExecutor& executor)
    {
        if (const LocalQueue* local = executor.local())
            return space_of_device(local->index);
        const std::optional<std::size_t> joined = join_device_of(node);
        if (!joined)
            return std::nullopt;
        return space_of_device(*joined);
    }

    /** @brief Builds a plain node per step, effect and record, and keeps the steps. */
    class StepFactory final : public PlannedNodeFactory
    {
        public:
            [[nodiscard]] Result<sushi_ptr<Node>> make(const PlannedStep& step) override
            {
                steps.push_back(step);
                return make_sushi<Node>();
            }

            [[nodiscard]] Result<sushi_ptr<Node>> make_effect(const PlannedEffect&) override
            {
                return make_sushi<Node>();
            }

            [[nodiscard]] Result<sushi_ptr<Node>> make_copy_record(const PlannedStep&) override
            {
                return make_sushi<Node>();
            }

            std::vector<PlannedStep> steps; /**< Steps built, in order. */
    };

    /** @brief Returns whether @p to is a successor of @p from. */
    bool precedes(const Node& from, const Node* to)
    {
        bool found = false;
        from.for_each_successor([&found, to](Node* successor) { found = found || successor == to; });
        return found;
    }

    /** @brief Returns the index in @p steps of the copy of [begin, end) from @p source to @p space, or nothing. */
    std::optional<std::size_t> copy_index(const std::vector<PlannedStep>& steps, MemorySpaceID source,
                                          MemorySpaceID space, std::size_t begin, std::size_t end)
    {
        for (std::size_t index = 0; index < steps.size(); ++index)
        {
            const PlannedStep& step = steps[index];
            if (step.kind == PlannedStepKind::Copy && step.source == source && step.space == space &&
                step.begin == begin && step.end == end)
                return index;
        }
        return std::nullopt;
    }

    /** @brief Holds one buffer on device 0 and the two device spaces of the doubles DeviceMemorySpace and FakeTransferPath. */
    class Small_SplitCoherence : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                for (const MemorySpaceID id : {K_DEVICE_0, K_DEVICE_1})
                    owned_.push_back(std::make_unique<DeviceMemorySpace>(
                        DeviceMemorySpaceDescription{id, id.value(), {}}, probe_));
                buffer_ = directory_.mint(HandleKind::Buffer, HandleFlags::None).handle;
                ASSERT_EQ(directory_.describe(buffer_, K_BYTES, ElementLayout{}, K_DEVICE_0), HandleStatus::Ok);
                ASSERT_EQ(directory_.set_instance(buffer_, K_DEVICE_0, &bytes_), HandleStatus::Ok);
            }

            /** @brief Returns a planner over both spaces and the fake path. */
            CoherencePlanner planner()
            {
                return CoherencePlanner(directory_, directory_, {owned_[0].get(), owned_[1].get()}, {&path_},
                                        uniform_transfer_cost());
            }

            /** @brief Returns the access of a split node whose part on each device writes its half of the buffer. */
            NodeAccess halves_written() const
            {
                NodeAccess split{true, K_DEVICE_0, {}, {BufferRegion(buffer_)}, {}};
                split.parts.push_back(NodeAccessPart{K_DEVICE_0, {}, {BufferRegion(buffer_, 0, K_HALF)}});
                split.parts.push_back(NodeAccessPart{K_DEVICE_1, {}, {BufferRegion(buffer_, K_HALF, K_HALF)}});
                return split;
            }

            ResidencyDirectory directory_{0};
            FixedMemoryProbe probe_;
            std::vector<std::unique_ptr<MemorySpace>> owned_;
            FakeTransferPath path_;
            GlobalHandle buffer_;
            unsigned char bytes_[K_BYTES] = {};
    };

    /** @brief Tests that the halves a JoinKind::None split wrote on two devices are copied to a reader on either. */
    TEST_F(Small_SplitCoherence, ANoneSplitWrittenOnTwoDevicesIsWholeForASuccessorOnEither)
    {
        CoherencePlanner subject = planner();
        const NodeAccess reader_on_0{true, K_DEVICE_0, {BufferRegion(buffer_)}, {}, {}};
        const NodeAccess reader_on_1{true, K_DEVICE_1, {BufferRegion(buffer_)}, {}, {}};

        const Result<CopyPlan> plan = subject.plan({halves_written(), reader_on_0, reader_on_1});

        ASSERT_TRUE(plan);
        const std::vector<PlannedStep>& steps = plan.value().steps;
        const std::optional<std::size_t> to_0 = copy_index(steps, K_DEVICE_1, K_DEVICE_0, K_HALF, K_BYTES);
        const std::optional<std::size_t> to_1 = copy_index(steps, K_DEVICE_0, K_DEVICE_1, 0, K_HALF);
        ASSERT_TRUE(to_0.has_value());
        ASSERT_TRUE(to_1.has_value());
        EXPECT_EQ(steps[*to_0].node, 1U);
        EXPECT_EQ(steps[*to_1].node, 2U);
    }

    /** @brief Tests that a fold over parts on two devices is a node after the parts that gets the other partial copied to it. */
    TEST_F(Small_SplitCoherence, AFoldOverPartsOnTwoDevicesReadsBothPartialsOnItsDevice)
    {
        auto split = std::make_shared<NodeSplit>();
        split->extent = 2;
        split->join = SplitJoin{JoinKind::Fold, OperationID{7}};
        auto placed = std::make_shared<PlacedSplit>();
        placed->parts = {SplitDispatchPart{PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 2}},
                         SplitDispatchPart{PartExecutor(LocalQueue{1}), SplitPart{0, 1, 2, 1, 2}}};
        placed->access = {PlacedSplitAccess{{}, {BufferRegion(buffer_, 0, K_HALF)}},
                          PlacedSplitAccess{{}, {BufferRegion(buffer_, K_HALF, K_HALF)}}};
        sushi_ptr<Node> parts = make_sushi<Node>();
        parts->declared_split = split;
        parts->placed_split = placed;
        parts->io_writes_.emplace_back(buffer_);
        parts->place_on(0);
        sushi_ptr<Node> reader = make_sushi<Node>();
        reader->io_reads_.emplace_back(buffer_);
        reader->place_on(1);
        parts->add_successor(reader.get());
        reader->in_degree.fetch_add(1);
        std::vector<sushi_ptr<Node>> nodes = {parts, reader};
        const SpaceOfNode space_of = [](const Node& node) -> std::optional<MemorySpaceID>
        {
            return space_of_device(*node.stated_placement());
        };
        CoherencePlanner subject = planner();
        StepFactory factory;

        ASSERT_TRUE(splice_plan(nodes, space_of, subject, factory, &space_of_part));

        ASSERT_GE(nodes.size(), 3U);
        Node* const fold = nodes[2].get();
        ASSERT_TRUE(is_fold_node(*fold));
        EXPECT_EQ(fold->stated_placement(), std::optional<std::size_t>(0));
        EXPECT_EQ(parts->placed_split->stage, SplitStage::Parts);
        EXPECT_TRUE(precedes(*parts, fold));
        EXPECT_TRUE(precedes(*fold, reader.get()));
        EXPECT_FALSE(precedes(*parts, reader.get()));
        // The partial the part on device 1 wrote reaches device 0 before the fold reads it there.
        const std::optional<std::size_t> to_fold = copy_index(factory.steps, K_DEVICE_1, K_DEVICE_0, K_HALF, K_BYTES);
        ASSERT_TRUE(to_fold.has_value());
        EXPECT_EQ(factory.steps[*to_fold].node, 1U);
        EXPECT_TRUE(precedes(*nodes[3 + *to_fold], fold));
    }

    /** @brief Tests that a split whose part runs on a worker is refused when no space of this machine receives it. */
    TEST_F(Small_SplitCoherence, ASplitWithAPartNoLocalSpaceReceivesIsRefusedAndLeavesTheGraphWhole)
    {
        auto split = std::make_shared<NodeSplit>();
        split->extent = 2;
        split->join = SplitJoin{JoinKind::Fold, OperationID{7}};
        auto placed = std::make_shared<PlacedSplit>();
        placed->parts = {SplitDispatchPart{PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 2}},
                         SplitDispatchPart{PartExecutor(WorkerDevice{3, DeviceKey{}}), SplitPart{0, 1, 2, 1, 2}}};
        placed->access = {PlacedSplitAccess{{}, {BufferRegion(buffer_, 0, K_HALF)}},
                          PlacedSplitAccess{{}, {BufferRegion(buffer_, K_HALF, K_HALF)}}};
        sushi_ptr<Node> parts = make_sushi<Node>();
        parts->declared_split = split;
        parts->placed_split = placed;
        parts->io_writes_.emplace_back(buffer_);
        parts->place_on(0);
        std::vector<sushi_ptr<Node>> nodes = {parts};
        const SpaceOfNode space_of = [](const Node& node) -> std::optional<MemorySpaceID>
        {
            return space_of_device(*node.stated_placement());
        };
        CoherencePlanner subject = planner();
        StepFactory factory;

        const Result<CopyPlan> spliced = splice_plan(nodes, space_of, subject, factory, &space_of_part);

        ASSERT_FALSE(spliced);
        EXPECT_EQ(spliced.error().code, ErrorCode::InvalidArgument);
        EXPECT_EQ(nodes.size(), 1U);
        EXPECT_EQ(parts->placed_split, placed);
    }

    /** @brief Returns a folding cut node over the buffer's halves, its parts on @p first and @p second. */
    sushi_ptr<Node> folding_node(GlobalHandle buffer, PartExecutor first, PartExecutor second)
    {
        auto split = std::make_shared<NodeSplit>();
        split->extent = 2;
        split->join = SplitJoin{JoinKind::Fold, OperationID{7}};
        auto placed = std::make_shared<PlacedSplit>();
        placed->parts = {SplitDispatchPart{first, SplitPart{0, 0, 1, 0, 2}},
                         SplitDispatchPart{second, SplitPart{0, 1, 2, 1, 2}}};
        placed->access = {PlacedSplitAccess{{}, {BufferRegion(buffer, 0, K_HALF)}},
                          PlacedSplitAccess{{}, {BufferRegion(buffer, K_HALF, K_HALF)}}};
        sushi_ptr<Node> parts = make_sushi<Node>();
        parts->declared_split = split;
        parts->placed_split = placed;
        parts->io_writes_.emplace_back(buffer);
        return parts;
    }

    /** @brief Returns the space a placed node runs on. */
    std::optional<MemorySpaceID> placed_space(const Node& node)
    {
        return space_of_device(*node.stated_placement());
    }

    /** @brief Tests that a worker's partial lands on the device the parts join on, so the fold reads it with no copy. */
    TEST_F(Small_SplitCoherence, AWorkerPartialLandsOnTheJoinDeviceAndNeedsNoCopyBeforeTheFold)
    {
        sushi_ptr<Node> parts = folding_node(buffer_, PartExecutor(LocalQueue{1}), PartExecutor(WorkerDevice{3, DeviceKey{}}));
        parts->place_on(0);
        std::vector<sushi_ptr<Node>> nodes = {parts};
        CoherencePlanner subject = planner();
        StepFactory factory;

        ASSERT_TRUE(splice_plan(nodes, &placed_space, subject, factory, &space_of_part_joined));

        ASSERT_GE(nodes.size(), 2U);
        Node* const fold = nodes[1].get();
        ASSERT_TRUE(is_fold_node(*fold));
        EXPECT_EQ(fold->stated_placement(), std::optional<std::size_t>(0));
        EXPECT_TRUE(copy_index(factory.steps, K_DEVICE_1, K_DEVICE_0, 0, K_HALF).has_value());
        EXPECT_FALSE(copy_index(factory.steps, K_DEVICE_1, K_DEVICE_0, K_HALF, K_BYTES).has_value());
    }

    /** @brief Tests that a fold whose parts all run on workers runs on the device the plan placed the node on. */
    TEST_F(Small_SplitCoherence, AllPartsOnWorkersFoldOnTheDeviceThePlanNamed)
    {
        sushi_ptr<Node> parts = folding_node(buffer_, PartExecutor(WorkerDevice{3, DeviceKey{}}),
                                             PartExecutor(WorkerDevice{4, DeviceKey{}}));
        parts->place_on(1);
        std::vector<sushi_ptr<Node>> nodes = {parts};
        CoherencePlanner subject = planner();
        StepFactory factory;

        ASSERT_TRUE(splice_plan(nodes, &placed_space, subject, factory, &space_of_part_joined));

        ASSERT_GE(nodes.size(), 2U);
        ASSERT_TRUE(is_fold_node(*nodes[1]));
        EXPECT_EQ(nodes[1]->stated_placement(), std::optional<std::size_t>(1));
        ASSERT_EQ(nodes[1]->placed_split->parts.size(), 1U);
        ASSERT_NE(nodes[1]->placed_split->parts[0].executor.local(), nullptr);
        EXPECT_EQ(nodes[1]->placed_split->parts[0].executor.local()->index, 1U);
    }

    /** @brief Tests that a folding node whose parts all run on workers and that names no device is refused. */
    TEST_F(Small_SplitCoherence, AFoldingNodeNoDeviceJoinsIsRefused)
    {
        sushi_ptr<Node> parts = folding_node(buffer_, PartExecutor(WorkerDevice{3, DeviceKey{}}),
                                             PartExecutor(WorkerDevice{4, DeviceKey{}}));
        std::vector<sushi_ptr<Node>> nodes = {parts};
        const SpaceOfNode space_of = [](const Node&) -> std::optional<MemorySpaceID> { return K_DEVICE_0; };
        CoherencePlanner subject = planner();
        StepFactory factory;

        const Result<CopyPlan> spliced =
            splice_plan(nodes, space_of, subject, factory, [](const Node&, const PartExecutor&) -> std::optional<MemorySpaceID>
            {
                return K_DEVICE_0;
            });

        ASSERT_FALSE(spliced);
        EXPECT_EQ(spliced.error().code, ErrorCode::InvalidArgument);
        EXPECT_EQ(nodes.size(), 1U);
    }
} // namespace
