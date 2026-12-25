/**************************************************************************/
/* partition_problem.hpp                                                  */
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
 * @file partition_problem.hpp
 * @brief Declares PartitionProblem, the nodes, buffers, edges and devices a partitioner reads.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/device_profile/device_profile.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/handle/transfer_path_id.hpp>
#include <SushiRuntime/machine/part_cost.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/machine/range_map.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/partitioning/buffer_range.hpp>
#include <SushiRuntime/partitioning/executor_link.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Holds one buffer of the graph: its handle, its declared size and, unless planned, its device. */
        struct PartitionBuffer
        {
            GlobalHandle handle;              /**< The buffer's handle. */
            std::uint64_t bytes = 0;          /**< Declared size, or the declared upper bound of a buffer that grows. */
            std::optional<PlannedExecutor> device;  /**< Device of a buffer with a stated residency; empty for Residency::Planned. */
        };

        /** @brief Holds one operand of a split, its node's operand resolved to the buffer it names. */
        struct PartitionOperand
        {
            GlobalHandle handle; /**< The buffer of the operand. */
            RangeMap map;        /**< The bytes of the buffer each part touches. */

            /** @brief Returns whether every field is equal. */
            [[nodiscard]] bool operator==(const PartitionOperand& other) const noexcept
            {
                return handle == other.handle && map == other.map;
            }
        };

        /**
         * @brief Holds the split a node declared: the axis, its length, the bytes of each operand a
         *        part touches and what a part costs.
         *
         * A part reads and writes exactly the bytes its operands' maps give it; the partitioner cuts
         * no node whose split writes nothing.
         */
        struct PartitionSplit
        {
            std::uint32_t axis = 0;                 /**< The axis, as the consumer numbers it. */
            std::uint64_t extent = 0;               /**< Length of the axis; zero states no split. */
            std::uint64_t grain = 1;                /**< The unit a cut falls on; 1 allows any cut. */
            std::vector<PartitionOperand> reads;    /**< The bytes each part reads. */
            std::vector<PartitionOperand> writes;   /**< The bytes each part writes. */
            PartCost cost;                          /**< What a part costs; all zero prices a part by its share of the node's cost. */
            bool is_local = false;                  /**< Whether an executor behind a link takes no part. */
        };

        /**
         * @brief Holds one node of the graph: its declared cost, its placement and the buffers it touches.
         *
         * A node that writes a buffer with a stated device is fixed to that device, as a placed node is. Only a
         * node the consumer placed is never cut; the parts of any other split node may run on any device.
         */
        struct PartitionNode
        {
            NodeCost cost;                     /**< Cost of one dispatch. */
            std::optional<PlannedExecutor> placed;   /**< Device the node runs on whole, if it is fixed. */
            bool consumer_placed = false;      /**< The consumer said where it runs; never cut. */
            std::vector<std::size_t> reads;    /**< Indices into PartitionProblem::buffers the node reads. */
            std::vector<std::size_t> writes;   /**< Indices into PartitionProblem::buffers the node writes. */
            std::optional<PartitionSplit> split; /**< The split the node declared; empty for a node that declares none. */
            std::optional<std::vector<BufferRange>> read_ranges;  /**< Bytes the node reads; empty reads each buffer of reads whole. */
            std::optional<std::vector<BufferRange>> write_ranges; /**< Bytes the node writes; empty writes each buffer of writes whole. */
        };

        /** @brief Holds one dependency: the reader waits on the writer and receives bytes from it. */
        struct PartitionEdge
        {
            std::size_t from = 0;     /**< Index of the earlier node; less than to. */
            std::size_t to = 0;       /**< Index of the later node. */
            std::uint64_t bytes = 0;  /**< Bytes that cross when the two nodes run in different pools. */
        };

        /**
         * @brief Holds one executor the partitioner may use: a device, its memory pool, its copy path and
         *        the link that reaches it.
         *
         * A device of this machine has no link. A device of a worker has the link of that worker, a pool
         * of its own and the profile the worker reported; a device reached through a link runs parts only.
         */
        struct PartitionDevice
        {
            PlannedExecutor executor; /**< The executor: a device of this machine or a worker's device. */
            std::uint32_t pool = 0;  /**< Memory pool the device draws from; devices that share memory share it. */
            TransferPathID copy_path; /**< Identity of the path a copy that leaves the device takes; its profile prices it. */
            std::shared_ptr<const ExecutorLink> link; /**< The link to the device's machine; null for this machine. */
            std::shared_ptr<const DeviceProfile> profile; /**< The profile its worker reported; null prices it by the cost model. */
        };

        /**
         * @brief Holds everything a partitioner reads, and nothing else.
         *
         * Nodes are in recording order, which is a topological order of the edges.
         */
        struct PartitionProblem
        {
            std::vector<PartitionNode> nodes;      /**< Nodes in recording order. */
            std::vector<PartitionBuffer> buffers;  /**< Buffers the nodes name by index. */
            std::vector<PartitionEdge> edges;      /**< Dependencies between nodes. */
            std::vector<PartitionDevice> devices;  /**< Devices of the machine, in any order. */
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
