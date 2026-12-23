/**************************************************************************/
/* graph_partition_problem.cpp                                            */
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
 * @file graph_partition_problem.cpp
 * @brief Implements make_graph_partition_problem().
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partition_session/graph_partition_problem.hpp>

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/coherence/coherence_planner.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/operand_map.hpp>
#include <SushiRuntime/partition_session/linked_executor_source.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>
#include <SushiRuntime/task/node_placement.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Numbers the buffers of a problem by handle, adding each on first sight. */
            class BufferIndex
            {
                public:
                    /** @brief Builds an index that adds to problem. */
                    BufferIndex(GraphPartitionProblem& built, const Graph::PlacementMemory& memory,
                                const Memory::ResidencyReader& directory, const std::vector<PartitionDevice>& devices)
                        : built_(&built), memory_(&memory), directory_(&directory), devices_(&devices)
                    {

                    }

                    /** @brief Returns the index of handle's buffer, or nothing for a buffer the problem leaves out. */
                    [[nodiscard]] std::optional<std::size_t> index_of(GlobalHandle handle)
                    {
                        if (handle.is_null() || has_flags(handle.flags(), HandleFlags::Borrowed) ||
                            has_flags(handle.flags(), HandleFlags::HostOnly))
                            return std::nullopt;
                        const auto found = indices_.find(handle);
                        if (found != indices_.end())
                            return found->second;

                        PartitionBuffer buffer;
                        buffer.handle = handle;
                        buffer.bytes = directory_->inspect(handle).size;
                        const std::optional<std::size_t> owner = memory_->owning_device(handle);
                        if (owner && *owner < devices_->size())
                            buffer.device = (*devices_)[*owner].executor;
                        else
                            ++built_->planned_buffers;
                        const std::size_t index = built_->problem.buffers.size();
                        built_->problem.buffers.push_back(std::move(buffer));
                        indices_.emplace(handle, index);
                        return index;
                    }

                    /** @brief Returns the bytes region names of buffer index. */
                    [[nodiscard]] std::uint64_t region_bytes(std::size_t index, const BufferRegion& region) const
                    {
                        const auto range =
                            byte_range(region, static_cast<std::size_t>(built_->problem.buffers[index].bytes));
                        return range.second - range.first;
                    }

                private:
                    /// @brief The problem buffers are added to.
                    GraphPartitionProblem* built_;

                    /// @brief Names the device that owns a buffer.
                    const Graph::PlacementMemory* memory_;

                    /// @brief Gives each buffer's size.
                    const Memory::ResidencyReader* directory_;

                    /// @brief Devices by index.
                    const std::vector<PartitionDevice>* devices_;

                    /// @brief Index of each buffer added so far.
                    std::map<GlobalHandle, std::size_t> indices_;
            };

            /**
             * @brief Resolves each operand map of a declared split to the buffer its operand names.
             * @return The operands, or InvalidArgument naming the node for a map past its kernel pointers.
             */
            [[nodiscard]] Result<std::vector<PartitionOperand>>
            resolve_operands(Graph::Node& node, std::size_t index, const std::vector<OperandMap>& maps)
            {
                const Graph::KernelPointers* pointers = node.kernel_pointers();
                const std::size_t count = pointers == nullptr ? 0 : pointers->size();
                std::vector<PartitionOperand> operands;
                operands.reserve(maps.size());
                for (const OperandMap& mapped : maps)
                {
                    if (mapped.operand >= count)
                        return make_error(Error{ErrorCode::InvalidArgument,
                                                "node " + std::to_string(index) + " declares a split over operand " +
                                                    std::to_string(mapped.operand) + ", past its " +
                                                    std::to_string(count) + " bound operands."});
                    operands.push_back(PartitionOperand{pointers->handle_of(mapped.operand), mapped.map});
                }
                return operands;
            }

            /** @brief Returns whether the executors linked lists know every buffer the kernel of node points to. */
            [[nodiscard]] bool knows_every_operand(const LinkedExecutorSource& linked, Graph::Node& node)
            {
                const Graph::KernelPointers* pointers = node.kernel_pointers();
                if (pointers == nullptr)
                    return false;
                for (std::size_t position = 0; position < pointers->size(); ++position)
                {
                    if (!linked.knows(pointers->handle_of(position)))
                        return false;
                }
                return true;
            }

            /**
             * @brief Returns the split the partitioner reads for a node's declared split.
             * @param linked Lists the executors behind a link; null when there is none.
             */
            [[nodiscard]] Result<PartitionSplit> partition_split(Graph::Node& node, std::size_t index,
                                                                 const NodeSplit& declared,
                                                                 const LinkedExecutorSource* linked)
            {
                Result<std::vector<PartitionOperand>> reads = resolve_operands(node, index, declared.reads);
                if (!reads)
                    return make_error(reads.error());
                Result<std::vector<PartitionOperand>> writes = resolve_operands(node, index, declared.writes);
                if (!writes)
                    return make_error(writes.error());
                PartitionSplit split;
                split.axis = declared.axis;
                split.extent = declared.extent;
                split.grain = declared.grain;
                split.reads = std::move(reads.value());
                split.writes = std::move(writes.value());
                split.cost = declared.cost;
                split.is_local = linked != nullptr && !knows_every_operand(*linked, node);
                return split;
            }

            /**
             * @brief Returns whether the consumer said where node runs, by a device it stated or a
             *        placement rule that matched it; the device a node of assigned holds is not the
             *        consumer's.
             */
            [[nodiscard]] bool is_placed_by_consumer(const Graph::Node& node,
                                                     const std::set<const Graph::Node*>& assigned)
            {
                return node.metadata.placement_rule.has_value() ||
                       (node.stated_placement() && assigned.count(&node) == 0);
            }

            /** @brief Returns whether the partitioner may move node; a node of assigned counts as unstated. */
            [[nodiscard]] bool is_movable(const Graph::Node& node, const Graph::PlacementMemory& memory,
                                          const std::set<const Graph::Node*>& assigned)
            {
                if (node.stated_placement() && assigned.count(&node) == 0)
                    return false;
                return node.kernel_addressing == Graph::KernelAddressing::Rebindable ||
                       !Graph::anchor_device(node, memory).has_value();
            }
        } // namespace

        Result<GraphPartitionProblem>
        make_graph_partition_problem(const std::vector<sushi_ptr<Graph::Node>>& nodes,
                                     const Graph::PlacementMemory& memory, const Memory::ResidencyReader& directory,
                                     const PlanningExecutors& executors,
                                     const std::set<const Graph::Node*>& assigned)
        {
            const std::vector<PartitionDevice>& devices = executors.devices;
            GraphPartitionProblem built;
            built.problem.devices = devices;
            BufferIndex buffers(built, memory, directory, devices);
            std::map<std::size_t, std::size_t> last_writer;
            std::map<std::pair<std::size_t, std::size_t>, std::uint64_t> edge_bytes;

            for (std::size_t index = 0; index < nodes.size(); ++index)
            {
                Graph::Node& node = *nodes[index];
                PartitionNode entry;
                entry.cost = node.metadata.cost.value_or(NodeCost{});
                // A part covers a fixed range, so a node whose window a step sets stays whole.
                if (node.declared_split != nullptr && node.bindings_ == nullptr)
                {
                    Result<PartitionSplit> split =
                        partition_split(node, index, *node.declared_split, executors.linked.get());
                    if (!split)
                        return make_error(split.error());
                    entry.split = std::move(split.value());
                    ++built.split_nodes;
                }
                for (const BufferRegion& region : node.io_reads_)
                {
                    const std::optional<std::size_t> buffer = buffers.index_of(region.base);
                    if (!buffer)
                        continue;
                    entry.reads.push_back(*buffer);
                    const auto writer = last_writer.find(*buffer);
                    if (writer != last_writer.end() && writer->second != index)
                        edge_bytes[{writer->second, index}] += buffers.region_bytes(*buffer, region);
                }
                for (const BufferRegion& region : node.io_writes_)
                {
                    const std::optional<std::size_t> buffer = buffers.index_of(region.base);
                    if (!buffer)
                        continue;
                    entry.writes.push_back(*buffer);
                    last_writer[*buffer] = index;
                }

                if (!is_movable(node, memory, assigned))
                {
                    const Result<std::size_t> placed = Graph::placement_of(node, memory);
                    if (!placed)
                        return make_error(placed.error());
                    if (placed.value() >= devices.size())
                        return make_error(Error{ErrorCode::InvalidArgument,
                                                "node " + std::to_string(index) + " is placed on device " +
                                                    std::to_string(placed.value()) + ", past the " +
                                                    std::to_string(devices.size()) + " devices of the runtime."});
                    entry.placed = devices[placed.value()].executor;
                }
                entry.consumer_placed = is_placed_by_consumer(node, assigned);
                built.problem.nodes.push_back(std::move(entry));
                built.nodes.push_back(&node);
            }

            // The map orders the edges by writer, then reader, so the problem is the same in every run.
            for (const auto& edge : edge_bytes)
                built.problem.edges.push_back(PartitionEdge{edge.first.first, edge.first.second, edge.second});
            return built;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
