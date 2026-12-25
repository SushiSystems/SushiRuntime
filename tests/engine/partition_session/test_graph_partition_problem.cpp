/**************************************************************************/
/* test_graph_partition_problem.cpp                                       */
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
 * @file test_graph_partition_problem.cpp
 * @brief Tests that make_graph_partition_problem() reads a graph's buffers, edges and fixed nodes.
 * @see tests/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/memory/residency_directory.hpp>
#include <SushiRuntime/partition_session/graph_partition_problem.hpp>
#include <SushiRuntime/partition_session/linked_executor_source.hpp>
#include <SushiRuntime/partition_session/planning_executors.hpp>
#include <SushiRuntime/task/in_memory_placement_memory.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>
#include <SushiRuntime/task/late_bindings.hpp>

#include "support/fake_profile_probe.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;
using SushiRuntime::Internal::Graph::InMemoryPlacementMemory;
using SushiRuntime::Internal::Graph::KernelPointers;
using SushiRuntime::Internal::Graph::KernelPointerSlot;
using SushiRuntime::Internal::Graph::LateBindings;
using SushiRuntime::Internal::Graph::Node;
using SushiRuntime::Internal::Memory::ElementLayout;
using SushiRuntime::Internal::Memory::ResidencyDirectory;

namespace
{
    /** @brief Returns a handle of directory with flags, described as bytes long on the host space. */
    GlobalHandle described_handle(ResidencyDirectory& directory, std::size_t bytes,
                                  HandleFlags flags = HandleFlags::None)
    {
        const GlobalHandle handle = directory.mint(HandleKind::Buffer, flags).handle;
        static_cast<void>(directory.describe(handle, bytes, ElementLayout{}, MemorySpaceID(0)));
        return handle;
    }

    /** @brief Returns two devices, host_key(1) and host_key(2), each in a pool of its own. */
    PlanningExecutors two_devices()
    {
        PlanningExecutors executors;
        executors.devices = {PartitionDevice{host_key(1), 1, TransferPathID::named("pcie"), nullptr, nullptr},
                             PartitionDevice{host_key(2), 2, TransferPathID::named("pcie"), nullptr, nullptr}};
        return executors;
    }

    /** @brief Stands for executors behind a link that know the buffers a test names and no other. */
    class KnowingSource final : public LinkedExecutorSource
    {
        public:
            /** @brief Builds a source whose executors know known. */
            explicit KnowingSource(std::vector<GlobalHandle> known) : known_(std::move(known))
            {

            }

            [[nodiscard]] std::vector<PartitionDevice> linked_executors() const override
            {
                return {};
            }

            [[nodiscard]] bool knows(GlobalHandle buffer) const override
            {
                return std::find(known_.begin(), known_.end(), buffer) != known_.end();
            }

            [[nodiscard]] std::uint64_t generation() const noexcept override
            {
                return 1;
            }

        private:
            /// @brief The buffers the executors know.
            std::vector<GlobalHandle> known_;
    };

    /** @brief Holds a writer of a planned buffer and a reader that writes a buffer device 1 owns. */
    class Small_GraphPartitionProblem : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                planned_ = described_handle(directory_, 64);
                owned_ = described_handle(directory_, 32);
                memory_.record(owned_, 1);
                writer_->io_writes_.emplace_back(planned_);
                reader_->io_reads_.emplace_back(planned_);
                reader_->io_writes_.emplace_back(owned_);
                nodes_ = {writer_, reader_};
            }

            /** @brief Gives the writer a kernel over both buffers and a split of 16 units that writes the first. */
            void split_the_writer()
            {
                writer_->kernel_pointers_ = std::make_unique<KernelPointers>(
                    std::vector<KernelPointerSlot>{KernelPointerSlot{planned_, nullptr, std::nullopt},
                                                   KernelPointerSlot{owned_, nullptr, std::nullopt}},
                    directory_);
                auto split = std::make_shared<NodeSplit>();
                split->extent = 16;
                split->writes = {OperandMap{0, RangeMap{BandMap{0, 4}}}};
                writer_->declared_split = split;
            }

            /** @brief Returns whether the writer's split is local when the executors behind a link know known. */
            [[nodiscard]] bool is_local_when_linked_know(std::vector<GlobalHandle> known)
            {
                PlanningExecutors executors = two_devices();
                executors.linked = std::make_shared<const KnowingSource>(std::move(known));
                const Result<GraphPartitionProblem> built =
                    make_graph_partition_problem(nodes_, memory_, directory_, executors);
                EXPECT_TRUE(built.has_value());
                return built.has_value() && built.value().problem.nodes[0].split->is_local;
            }

            ResidencyDirectory directory_{0};
            InMemoryPlacementMemory memory_{{0, 0}};
            GlobalHandle planned_;
            GlobalHandle owned_;
            sushi_ptr<Node> writer_ = make_sushi<Node>();
            sushi_ptr<Node> reader_ = make_sushi<Node>();
            std::vector<sushi_ptr<Node>> nodes_;
    };

    TEST_F(Small_GraphPartitionProblem, ABufferADeviceOwnsKeepsItAndAnyOtherIsPlanned)
    {
        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        ASSERT_EQ(built.value().problem.buffers.size(), 2u);
        EXPECT_FALSE(built.value().problem.buffers[0].device.has_value());
        EXPECT_EQ(built.value().problem.buffers[0].bytes, 64u);
        EXPECT_EQ(built.value().problem.buffers[1].device, host_key(2));
        EXPECT_EQ(built.value().planned_buffers, 1u);
    }

    TEST_F(Small_GraphPartitionProblem, AReaderWaitsOnTheLastWriterForTheBytesItReads)
    {
        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        ASSERT_EQ(built.value().problem.edges.size(), 1u);
        EXPECT_EQ(built.value().problem.edges[0].from, 0u);
        EXPECT_EQ(built.value().problem.edges[0].to, 1u);
        EXPECT_EQ(built.value().problem.edges[0].bytes, 64u);
    }

    TEST_F(Small_GraphPartitionProblem, AFixedToHomeNodeWhoseAnchorADeviceOwnsStaysOnThatDevice)
    {
        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        EXPECT_FALSE(built.value().problem.nodes[0].placed.has_value());
        EXPECT_EQ(built.value().problem.nodes[1].placed, host_key(2));
    }

    TEST_F(Small_GraphPartitionProblem, ANodeThatDeclaresASplitCarriesItsAxisAndExtent)
    {
        auto split = std::make_shared<NodeSplit>();
        split->axis = 2;
        split->extent = 96;
        writer_->declared_split = split;

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        ASSERT_TRUE(built.value().problem.nodes[0].split.has_value());
        EXPECT_EQ(built.value().problem.nodes[0].split->axis, 2u);
        EXPECT_EQ(built.value().problem.nodes[0].split->extent, 96u);
        EXPECT_FALSE(built.value().problem.nodes[1].split.has_value());
        EXPECT_EQ(built.value().split_nodes, 1u);
    }

    TEST_F(Small_GraphPartitionProblem, Regression_ANodeWhoseWindowAStepSetsIsNotCut)
    {
        auto split = std::make_shared<NodeSplit>();
        split->extent = 96;
        writer_->declared_split = split;
        writer_->bindings_ = std::make_shared<LateBindings>();

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        EXPECT_FALSE(built.value().problem.nodes[0].split.has_value());
        EXPECT_EQ(built.value().split_nodes, 0u);
    }

    TEST_F(Small_GraphPartitionProblem, ASplitsOperandMapsNameTheBuffersOfTheNodesOperands)
    {
        writer_->kernel_pointers_ = std::make_unique<KernelPointers>(
            std::vector<KernelPointerSlot>{KernelPointerSlot{planned_, nullptr, std::nullopt}}, directory_);
        auto split = std::make_shared<NodeSplit>();
        split->extent = 16;
        split->writes = {OperandMap{0, RangeMap{BandMap{0, 4}}}};
        split->cost.operations.linear = 3;
        writer_->declared_split = split;

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        const PartitionSplit& resolved = *built.value().problem.nodes[0].split;
        ASSERT_EQ(resolved.writes.size(), 1u);
        EXPECT_EQ(resolved.writes[0].handle, planned_);
        EXPECT_EQ(resolved.writes[0].map, (RangeMap{BandMap{0, 4}}));
        EXPECT_EQ(resolved.cost, split->cost);
    }

    /**
     * @brief Tests that a split is local while the executors behind a link lack a buffer of its kernel, the one no
     *        map names included.
     */
    TEST_F(Small_GraphPartitionProblem, Regression_ASplitOverABufferTheLinkedExecutorsDoNotKnowIsLocal)
    {
        split_the_writer();

        EXPECT_TRUE(is_local_when_linked_know({planned_}));
        EXPECT_FALSE(is_local_when_linked_know({planned_, owned_}));
    }

    /** @brief Tests that a split is not local when no executor sits behind a link. */
    TEST_F(Small_GraphPartitionProblem, ASplitWithNoLinkedExecutorIsNotLocal)
    {
        split_the_writer();

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        EXPECT_FALSE(built.value().problem.nodes[0].split->is_local);
    }

    TEST_F(Small_GraphPartitionProblem, ASplitOverAnOperandPastTheNodesOperandsIsRefused)
    {
        auto split = std::make_shared<NodeSplit>();
        split->extent = 16;
        split->writes = {OperandMap{1, RangeMap{BandMap{0, 4}}}};
        writer_->declared_split = split;

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_FALSE(built.has_value());
        EXPECT_EQ(built.error().code, ErrorCode::InvalidArgument);
    }

    TEST_F(Small_GraphPartitionProblem,
           Regression_ANodeAPlacementRuleMatchedCountsAsPlacedByTheConsumer)
    {
        writer_->metadata.placement_rule = 0;

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        EXPECT_TRUE(built.value().problem.nodes[0].consumer_placed);
        EXPECT_FALSE(built.value().problem.nodes[1].consumer_placed);
    }

    TEST_F(Small_GraphPartitionProblem, ABorrowedBufferIsLeftOut)
    {
        const GlobalHandle borrowed = described_handle(directory_, 16, HandleFlags::Borrowed);
        writer_->io_reads_.emplace_back(borrowed);

        const Result<GraphPartitionProblem> built =
            make_graph_partition_problem(nodes_, memory_, directory_, two_devices());

        ASSERT_TRUE(built.has_value());
        EXPECT_EQ(built.value().problem.buffers.size(), 2u);
        EXPECT_TRUE(built.value().problem.nodes[0].reads.empty());
    }
} // namespace
