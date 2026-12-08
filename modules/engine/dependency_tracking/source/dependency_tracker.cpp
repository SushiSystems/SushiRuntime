/**************************************************************************/
/* dependency_tracker.cpp                                                 */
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
 * @file dependency_tracker.cpp
 * @brief Resolves read and write hazards between graph nodes from an interval index per buffer.
 * @author Mustafa Garip
 */

#include <SushiRuntime/dependency_tracking/dependency_tracker.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <thread>
#include <vector>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        namespace
        {
            /** @brief Reports whether a region names every byte of its buffer. */
            bool is_whole_buffer(const SushiRuntime::BufferRegion& region) noexcept
            {
                return region.offset == 0 && region.length == SushiRuntime::BufferRegion::K_WHOLE;
            }

            /** @brief Holds one spin flag alone for the life of the guard. */
            class SpinGuard final
            {
                public:
                    /** @brief Spins until the flag is free, then takes it. */
                    explicit SpinGuard(std::atomic<bool>& flag) noexcept : flag_(flag)
                    {
                        while (flag_.exchange(true, std::memory_order_acquire))
                            while (flag_.load(std::memory_order_relaxed))
                                std::this_thread::yield();
                    }

                    SpinGuard(const SpinGuard&) = delete;
                    SpinGuard& operator=(const SpinGuard&) = delete;
                    SpinGuard(SpinGuard&&) = delete;
                    SpinGuard& operator=(SpinGuard&&) = delete;

                    /** @brief Releases the flag. */
                    ~SpinGuard()
                    {
                        flag_.store(false, std::memory_order_release);
                    }

                private:
                    std::atomic<bool>& flag_;  /**< The flag held. */
            };

            /** @brief Keeps a node's position counted in flight until its accesses are resolved. */
            class InFlightGuard final
            {
                public:
                    /** @brief Counts one more node in flight. */
                    explicit InFlightGuard(std::atomic<std::size_t>& in_flight) noexcept : in_flight_(in_flight)
                    {
                        in_flight_.fetch_add(1, std::memory_order_seq_cst);
                    }

                    InFlightGuard(const InFlightGuard&) = delete;
                    InFlightGuard& operator=(const InFlightGuard&) = delete;
                    InFlightGuard(InFlightGuard&&) = delete;
                    InFlightGuard& operator=(InFlightGuard&&) = delete;

                    /** @brief Counts the node as resolved. */
                    ~InFlightGuard()
                    {
                        in_flight_.fetch_sub(1, std::memory_order_seq_cst);
                    }

                private:
                    std::atomic<std::size_t>& in_flight_;  /**< The count of nodes in flight. */
            };
        }

        DependencyTracker::DependencyTracker()
        {

        }

        DependencyTracker::~DependencyTracker()
        {

        }

        /**
         * @brief Forgets every access and rewinds the record blocks (modules/engine/dependency_tracking/README.md).
         */
        void DependencyTracker::reset()
        {
            // reset() runs only after recording has finished (modules/engine/graph/README.md).
            if (access_count_.load(std::memory_order_relaxed) == 0)
                return;

            histories_.for_each([this](BufferHistory& history)
            {
                registry_[shard_of(history.base)].buffers.store(nullptr, std::memory_order_relaxed);
            });

            accesses_.rewind();
            histories_.rewind();
            access_count_.store(0, std::memory_order_relaxed);
            next_position_.store(0, std::memory_order_relaxed);
            visit_count_.store(0, std::memory_order_relaxed);
        }

        /**
         * @brief Returns the history of a buffer, adding it to its shard if absent.
         * @return The one history every caller agrees on for this buffer.
         */
        BufferHistory& DependencyTracker::history_of(SushiRuntime::GlobalHandle base)
        {
            ResourceState& state = registry_[shard_of(base)];
            BufferHistory* head = state.buffers.load(std::memory_order_acquire);
            BufferHistory* scanned_from = nullptr;
            BufferHistory* fresh = nullptr;

            for (;;)
            {
                for (BufferHistory* history = head; history != scanned_from; history = history->next)
                    if (history->base == base)
                        return *history;

                if (!fresh)
                {
                    fresh = histories_.obtain();
                    fresh->base = base;
                    fresh->busy.store(false, std::memory_order_relaxed);
                    fresh->writes.clear();
                    fresh->reads.clear();
                    fresh->next_sequence = 0;
                    fresh->highest_position = 0;
                }

                // Every history from head onward has been scanned for base.
                scanned_from = head;
                fresh->next = head;
                if (state.buffers.compare_exchange_weak(head, fresh, std::memory_order_acq_rel,
                                                        std::memory_order_acquire))
                    return *fresh;
            }
        }

        /**
         * @brief Places a node in the order of nodes, then resolves each tracked region of it.
         * @return The number of regions that named no base.
         */
        std::size_t DependencyTracker::resolve_node(Node* node,
                                                    const std::vector<SushiRuntime::BufferRegion>& reads,
                                                    const std::vector<SushiRuntime::BufferRegion>& writes)
        {
            NodePlacement placement(*this);
            std::size_t untracked = 0;
            for (const SushiRuntime::BufferRegion& region : reads)
            {
                if (region.valid())
                    placement.resolve(node, region, false);
                else
                    ++untracked;
            }
            for (const SushiRuntime::BufferRegion& region : writes)
            {
                if (region.valid())
                    placement.resolve(node, region, true);
                else
                    ++untracked;
            }
            return untracked;
        }

        /** @brief Counts the node in flight before it draws, so a lower position is never missed. */
        DependencyTracker::NodePlacement::NodePlacement(DependencyTracker& tracker) noexcept
            : tracker_(tracker)
        {
            tracker_.in_flight_.fetch_add(1, std::memory_order_seq_cst);
            position_ = tracker_.next_position_.fetch_add(1, std::memory_order_seq_cst);
        }

        /** @brief Counts the node as resolved. */
        DependencyTracker::NodePlacement::~NodePlacement()
        {
            tracker_.in_flight_.fetch_sub(1, std::memory_order_seq_cst);
        }

        /** @brief Resolves one access of the placed node at its position. */
        void DependencyTracker::NodePlacement::resolve(Node* node, const SushiRuntime::BufferRegion& region,
                                                       bool is_write)
        {
            tracker_.resolve_at(node, region, is_write, position_);
        }

        /** @brief Resolves a node of one access, placed when it takes the buffer's history. */
        void DependencyTracker::resolve(Node* node, const SushiRuntime::BufferRegion& region, bool is_write)
        {
            InFlightGuard in_flight(in_flight_);
            resolve_at(node, region, is_write, std::nullopt);
        }

        /**
         * @brief Adds the edges between one access and the overlapping accesses of other nodes.
         * @see modules/engine/dependency_tracking/README.md
         */
        void DependencyTracker::resolve_at(Node* node, const SushiRuntime::BufferRegion& region, bool is_write,
                                           std::optional<std::uint64_t> position)
        {
            access_count_.fetch_add(1, std::memory_order_relaxed);
            BufferHistory& history = history_of(region.base);

            AccessNode* current = accesses_.obtain();
            current->task = node;
            current->is_write = is_write;
            current->region = region;

            SpinGuard guard(history.busy);
            const std::uint64_t place = position ? *position : next_position_.fetch_add(1, std::memory_order_seq_cst);
            current->sequence = history.next_sequence++;
            current->position = place;

            // The newest write placed no later than this node that contains the region bounds the walk.
            const AccessNode* cover = nullptr;
            std::size_t examined = history.writes.visit_overlapping(region, [&](const AccessNode& write)
            {
                if (write.position <= place && write.region.overlaps(region) && write.region.contains(region) &&
                    (!cover || write.position > cover->position ||
                     (write.position == cover->position && write.sequence > cover->sequence)))
                    cover = &write;
            });
            const std::uint64_t oldest = cover ? cover->position : 0;

            auto order_against = [&](const AccessNode& other)
            {
                if (other.task == node || !other.region.overlaps(region))
                    return;
                if (other.position < place && other.position >= oldest)
                    add_dependency(other.task, node);
                else if (other.position > place)
                    add_dependency(node, other.task);
            };
            examined += history.writes.visit_overlapping(region, order_against);
            if (is_write)
                examined += history.reads.visit_overlapping(region, order_against);
            visit_count_.fetch_add(examined, std::memory_order_relaxed);

            // Only this node is in flight and none is placed after it, so no entry can be reached again.
            if (is_write && is_whole_buffer(region) && history.highest_position <= place &&
                in_flight_.load(std::memory_order_seq_cst) == 1)
            {
                history.writes.clear();
                history.reads.clear();
            }
            history.highest_position = std::max(history.highest_position, place);
            (is_write ? history.writes : history.reads).insert(current);
        }

        /**
         * @brief Adds a successor edge between two nodes unless it exists (modules/engine/graph/README.md).
         * @param from The source node.
         * @param to The target node that depends on the source node.
         */
        void DependencyTracker::add_dependency(Node* from, Node* to)
        {
            if (!from || !to || from == to)
                return;

            const std::size_t group = (reinterpret_cast<std::uintptr_t>(from) / alignof(Node)) % K_EDGE_LOCK_COUNT;
            SpinGuard guard(edge_locks_[group].busy);

            const std::int32_t count = from->inline_successor_count.load(std::memory_order_relaxed);
            const std::int32_t inline_count = std::min(count, Node::K_MAX_INLINE_SUCCESSORS);
            for (std::int32_t i = 0; i < inline_count; ++i)
                if (from->inline_successors[i] == to)
                    return;

            for (SuccessorNode* spill = from->successor_list.load(std::memory_order_relaxed); spill; spill = spill->next)
                if (spill->target == to)
                    return;

            from->add_successor(to);
            to->in_degree.fetch_add(1, std::memory_order_relaxed);
        }

        /** @brief Returns the number of accesses resolved since the last reset(). */
        std::size_t DependencyTracker::access_count() const noexcept
        {
            return access_count_.load(std::memory_order_relaxed);
        }

        /** @brief Returns the number of record blocks allocated over the tracker's life. */
        std::size_t DependencyTracker::block_count() const noexcept
        {
            return accesses_.block_count() + histories_.block_count();
        }

        /** @brief Returns the index nodes resolve() examined since the last reset(). */
        std::size_t DependencyTracker::visit_count() const noexcept
        {
            return visit_count_.load(std::memory_order_relaxed);
        }

    } // namespace Graph
} // namespace SushiRuntime
