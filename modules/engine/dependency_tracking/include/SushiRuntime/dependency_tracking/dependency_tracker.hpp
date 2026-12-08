/**************************************************************************/
/* dependency_tracker.hpp                                                 */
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
 * @file dependency_tracker.hpp
 * @brief Declares DependencyTracker, which orders tasks by the regions they access.
 * @author Mustafa Garip
 * @see modules/engine/dependency_tracking/README.md
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/core/common.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/region/buffer_region.hpp>

#include <SushiRuntime/record_blocks/record_blocks.hpp>

#include <SushiRuntime/dependency_tracking/access_index.hpp>

namespace SushiRuntime 
{
    namespace Internal::Graph
    {
        struct Node;

        /**
         * @brief Holds the access history of one buffer inside a shard.
         * @see modules/engine/dependency_tracking/README.md
         */
        struct BufferHistory
        {
            SushiRuntime::GlobalHandle base;       /**< The buffer this history belongs to. */
            std::atomic<bool> busy{false};         /**< Set while one resolve() holds the history. */
            AccessIndex writes;                    /**< Writes since the newest whole-buffer write. */
            AccessIndex reads;                     /**< Reads since the newest whole-buffer write. */
            std::uint64_t next_sequence = 0;       /**< Sequence the next access receives. */
            std::uint64_t highest_position = 0;    /**< Highest node position among the entries. */
            BufferHistory* next = nullptr;         /**< The next buffer of the same shard. */
        };

        /**
         * @brief Holds the buffers of one shard, aligned to a cache line against false sharing.
         * @see modules/engine/dependency_tracking/README.md
         */
        struct alignas(SushiRuntime::K_CACHE_LINE_SIZE) ResourceState
        {
            std::atomic<BufferHistory*> buffers{nullptr}; /**< The newest buffer added to the shard. */
        };

        /**
         * @brief Holds the flag that makes edge additions from one group of nodes exclusive.
         * @see modules/engine/dependency_tracking/README.md
         */
        struct alignas(SushiRuntime::K_CACHE_LINE_SIZE) EdgeLock
        {
            std::atomic<bool> busy{false}; /**< Set while one add_dependency() holds the group. */
        };

        /**
         * @brief Orders tasks by the regions they access, safely from several threads at once.
         * @see modules/engine/dependency_tracking/README.md
         */
        class SUSHIRUNTIME_API DependencyTracker
        {
            public:
                /**
                 * @brief Holds one node's position in the order of nodes while its accesses resolve.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                class SUSHIRUNTIME_API NodePlacement final
                {
                    public:
                        /** @brief Counts the node in flight and draws its position. */
                        explicit NodePlacement(DependencyTracker& tracker) noexcept;

                        NodePlacement(const NodePlacement&) = delete;
                        NodePlacement& operator=(const NodePlacement&) = delete;
                        NodePlacement(NodePlacement&&) = delete;
                        NodePlacement& operator=(NodePlacement&&) = delete;

                        /** @brief Counts the node as resolved. */
                        ~NodePlacement();

                        /**
                         * @brief Orders one access of the node against every other node's accesses.
                         * @pre region is valid, and every call of one placement names the same node.
                         */
                        void resolve(Node* node, const SushiRuntime::BufferRegion& region, bool is_write);

                    private:
                        DependencyTracker& tracker_;  /**< The tracker the node is placed in. */
                        std::uint64_t position_;      /**< The node's place in the order of nodes. */
                };

                /**
                 * @brief Constructs an empty tracker.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                DependencyTracker();

                DependencyTracker(const DependencyTracker&) = delete;
                DependencyTracker& operator=(const DependencyTracker&) = delete;
                DependencyTracker(DependencyTracker&&) = delete;
                DependencyTracker& operator=(DependencyTracker&&) = delete;

                /**
                 * @brief Frees the record blocks the tracker holds.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                ~DependencyTracker();

                /**
                 * @brief Forgets every access and rewinds the record blocks without freeing them.
                 * @pre No resolve() runs; the owner calls it after recording has finished.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                void reset();

                /**
                 * @brief Orders a node against earlier and later nodes by all its accesses at once.
                 * @return The number of regions that named no base and so were not tracked.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                std::size_t resolve_node(Node* node, const std::vector<SushiRuntime::BufferRegion>& reads,
                                         const std::vector<SushiRuntime::BufferRegion>& writes);

                /**
                 * @brief Orders a node of one access against the other nodes by RAW, WAR and WAW.
                 * @param region The byte interval accessed; a bare handle names the whole buffer.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                void resolve(Node* node, const SushiRuntime::BufferRegion& region, bool is_write);

                /**
                 * @brief Makes @p to wait for @p from, once, whichever threads add edges.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                void add_dependency(Node* from, Node* to);

                /** @brief Returns the number of accesses resolved since the last reset(). */
                [[nodiscard]] std::size_t access_count() const noexcept;

                /** @brief Returns the number of record blocks allocated over the tracker's life. */
                [[nodiscard]] std::size_t block_count() const noexcept;

                /** @brief Returns the index nodes resolve() examined since the last reset(). */
                [[nodiscard]] std::size_t visit_count() const noexcept;

                /** @brief Returns the shard the history of a buffer is kept in. */
                [[nodiscard]] std::size_t shard_of(SushiRuntime::GlobalHandle base) const noexcept
                {
                    return std::hash<SushiRuntime::GlobalHandle>{}(base) % K_SHARD_COUNT;
                }

            private:
                /** @brief Number of shards the buffers are spread over. */
                static constexpr std::size_t K_SHARD_COUNT = 1024;

                /** @brief Number of groups the edge additions are spread over. */
                static constexpr std::size_t K_EDGE_LOCK_COUNT = 64;

                /**
                 * @brief Returns the history of a buffer, adding it to its shard if absent.
                 * @see modules/engine/dependency_tracking/README.md
                 */
                BufferHistory& history_of(SushiRuntime::GlobalHandle base);

                /**
                 * @brief Orders one access of a node placed at @p position, or drawn under the history.
                 * @pre The caller has raised in_flight_ for this node.
                 */
                void resolve_at(Node* node, const SushiRuntime::BufferRegion& region, bool is_write,
                                std::optional<std::uint64_t> position);

                std::array<ResourceState, K_SHARD_COUNT> registry_;     /**< One root per shard. */
                std::array<EdgeLock, K_EDGE_LOCK_COUNT> edge_locks_;    /**< Flags of the edge groups. */
                Internal::RecordBlocks<AccessNode> accesses_;            /**< Records of the accesses. */
                Internal::RecordBlocks<BufferHistory> histories_;        /**< Records of the buffers. */
                std::atomic<std::uint64_t> next_position_{0};           /**< Position the next node receives. */
                std::atomic<std::size_t> in_flight_{0};                 /**< Nodes holding a position, not yet resolved. */
                std::atomic<std::size_t> access_count_{0};              /**< Accesses since reset(). */
                std::atomic<std::size_t> visit_count_{0};               /**< Index nodes examined since reset(). */
        };

    } // namespace Graph
} // namespace SushiRuntime