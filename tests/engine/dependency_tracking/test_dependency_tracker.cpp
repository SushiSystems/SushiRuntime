/**************************************************************************/
/* test_dependency_tracker.cpp                                            */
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
 * @file test_dependency_tracker.cpp
 * @brief Tests DependencyTracker's edges, its reset, its record blocks and concurrent resolves.
 * @see tests/engine/dependency_tracking/README.md
 * @author Mustafa Garip
 */


#include <algorithm>
#include <cstdint>
#include <map>
#include <numeric>
#include <optional>
#include <random>
#include <set>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/node.hpp>

#include <SushiRuntime/dependency_tracking/dependency_tracker.hpp>

#include "support/made_up_handle.hpp"

using namespace SushiRuntime;

/** @brief Tests the edges the lock-free DependencyTracker creates between raw nodes. */
namespace DependencyTrackerTests
{
    using namespace SushiRuntime::Internal::Graph;

    namespace
    {
        /**
         * @brief Helper to retrieve the in_degree of a node.
         *
         * @param n The node to inspect.
         * @return The current in_degree count.
         */
        int in_degree_of(const sushi_ptr<Node>& n)
        {
            return n->in_degree.load(std::memory_order_relaxed);
        }
    }

    /**
     * @brief Tests that a read after a write creates a single RAW edge.
     *
     * Simulates a writer followed by a reader accessing the same buffer, ensuring
     * the reader's incoming edge count increments.
     */
    TEST(Small_DependencyTrackerTest, RawCreatesEdge)
    {
        DependencyTracker tracker;
        auto writer = make_sushi<Node>();
        auto reader = make_sushi<Node>();

        const GlobalHandle p = TestSupport::made_up_handle(1);

        tracker.resolve(writer.get(), SushiRuntime::BufferRegion(p), true);
        tracker.resolve(reader.get(), SushiRuntime::BufferRegion(p), false);

        EXPECT_EQ(in_degree_of(writer), 0);
        EXPECT_EQ(in_degree_of(reader), 1) << "Reader must depend on the preceding writer (RAW).";

        tracker.reset();
    }

    /**
     * @brief Tests that a write after a read creates a WAR edge.
     *
     * The writer follows a reader of the same buffer with no write in between, so the
     * writer's incoming edge count is the one edge to the reader.
     */
    TEST(Small_DependencyTrackerTest, WarCreatesEdge)
    {
        DependencyTracker tracker;
        auto reader = make_sushi<Node>();
        auto writer = make_sushi<Node>();

        const GlobalHandle p = TestSupport::made_up_handle(1);

        tracker.resolve(reader.get(), SushiRuntime::BufferRegion(p), false);
        tracker.resolve(writer.get(), SushiRuntime::BufferRegion(p), true);

        EXPECT_EQ(in_degree_of(writer), 1) << "Write must depend on the prior read (WAR).";

        tracker.reset();
    }

    /**
     * @brief Tests that a write after a write creates a WAW edge.
     *
     * The second writer follows the first with no read in between.
     */
    TEST(Small_DependencyTrackerTest, WawCreatesEdge)
    {
        DependencyTracker tracker;
        auto first = make_sushi<Node>();
        auto second = make_sushi<Node>();

        const GlobalHandle p = TestSupport::made_up_handle(1);

        tracker.resolve(first.get(), SushiRuntime::BufferRegion(p), true);
        tracker.resolve(second.get(), SushiRuntime::BufferRegion(p), true);

        EXPECT_EQ(in_degree_of(second), 1) << "Write must depend on the prior write (WAW).";

        tracker.reset();
    }

    /**
     * @brief Tests that multiple readers of the same writer don't depend on each other.
     *
     * Ensures that Read-After-Read (RAR) operations remain parallel and only
     * depend on the preceding write.
     */
    TEST(Small_DependencyTrackerTest, ReadersDependOnWriterNotEachOther)
    {
        DependencyTracker tracker;
        auto writer = make_sushi<Node>();
        auto r1 = make_sushi<Node>();
        auto r2 = make_sushi<Node>();

        const GlobalHandle p = TestSupport::made_up_handle(1);

        tracker.resolve(writer.get(), SushiRuntime::BufferRegion(p), true);
        tracker.resolve(r1.get(), SushiRuntime::BufferRegion(p), false);
        tracker.resolve(r2.get(), SushiRuntime::BufferRegion(p), false);

        EXPECT_EQ(in_degree_of(r1), 1);
        EXPECT_EQ(in_degree_of(r2), 1) << "Second reader must depend only on the writer, not on the first reader (RAR is parallel).";

        tracker.reset();
    }

    /**
     * @brief Tests that multiple shared buffers between the same nodes create only one edge.
     *
     * When a writer and a reader access two distinct buffers, the dependency tracker
     * should deduplicate this into a single logical dependency edge.
     */
    TEST(Small_DependencyTrackerTest, SharedBuffersCreateSingleEdge)
    {
        DependencyTracker tracker;
        auto writer = make_sushi<Node>();
        auto reader = make_sushi<Node>();

        const GlobalHandle pa = TestSupport::made_up_handle(1);
        const GlobalHandle pb = TestSupport::made_up_handle(2);

        tracker.resolve(writer.get(), SushiRuntime::BufferRegion(pa), true);
        tracker.resolve(writer.get(), SushiRuntime::BufferRegion(pb), true);
        tracker.resolve(reader.get(), SushiRuntime::BufferRegion(pa), false); // edge writer -> reader
        tracker.resolve(reader.get(), SushiRuntime::BufferRegion(pb), false); // same edge again -> must dedup

        EXPECT_EQ(in_degree_of(reader), 1) << "Two shared buffers between the same pair must add only one edge.";

        tracker.reset();
    }

    /**
     * @brief Tests that writing the same buffer twice by the same node does not create a
     *        self-dependency.
     *
     * Resolving a write operation multiple times on the same node should never increment
     * its own dependency degree.
     */
    TEST(Small_DependencyTrackerTest, NoSelfDependency)
    {
        DependencyTracker tracker;
        auto node = make_sushi<Node>();

        const GlobalHandle p = TestSupport::made_up_handle(1);

        tracker.resolve(node.get(), SushiRuntime::BufferRegion(p), true);
        tracker.resolve(node.get(), SushiRuntime::BufferRegion(p), true);

        EXPECT_EQ(in_degree_of(node), 0) << "A node must not depend on its own earlier access.";

        tracker.reset();
    }

    using SushiRuntime::BufferRegion;

    /**
     * @brief Tests that writes to disjoint sub-regions of one allocation stay parallel.
     *
     * Two writers touching non-overlapping byte ranges of the same base must not be
     * ordered — the core win of region identity over whole-buffer identity.
     */
    TEST(Small_DependencyTrackerTest, DisjointSubRegionsAreParallel)
    {
        DependencyTracker tracker;
        auto w1 = make_sushi<Node>();
        auto w2 = make_sushi<Node>();

        const GlobalHandle base = TestSupport::made_up_handle(1);
        tracker.resolve(w1.get(), BufferRegion{base, 0, 32}, true);
        tracker.resolve(w2.get(), BufferRegion{base, 32, 32}, true);

        EXPECT_EQ(in_degree_of(w2), 0)
            << "Writes to disjoint halves of one buffer must not serialize.";

        tracker.reset();
    }

    /**
     * @brief Tests that writes to overlapping sub-regions are ordered (WAW).
     *
     * Ranges [0,40) and [32,64) share bytes [32,40), so the second writer must
     * depend on the first.
     */
    TEST(Small_DependencyTrackerTest, OverlappingSubRegionsAreOrdered)
    {
        DependencyTracker tracker;
        auto w1 = make_sushi<Node>();
        auto w2 = make_sushi<Node>();

        const GlobalHandle base = TestSupport::made_up_handle(1);
        tracker.resolve(w1.get(), BufferRegion{base, 0, 40}, true);
        tracker.resolve(w2.get(), BufferRegion{base, 32, 32}, true);

        EXPECT_EQ(in_degree_of(w2), 1) << "Overlapping writes (WAW) must be ordered.";

        tracker.reset();
    }

    /**
     * @brief Tests that a whole-buffer access conflicts with any sub-region of it.
     *
     * A bare handle is the whole-buffer region, which contains every
     * sub-region of the same allocation, so it serializes against them.
     */
    TEST(Small_DependencyTrackerTest, WholeBufferConflictsWithSubRegion)
    {
        DependencyTracker tracker;
        auto whole = make_sushi<Node>();
        auto part  = make_sushi<Node>();

        const GlobalHandle base = TestSupport::made_up_handle(1);
        tracker.resolve(whole.get(), SushiRuntime::BufferRegion(base), true);                 // whole-buffer write
        tracker.resolve(part.get(), BufferRegion{base, 16, 8}, true);

        EXPECT_EQ(in_degree_of(part), 1)
            << "A sub-region write must order after a prior whole-buffer write.";

        tracker.reset();
    }

    /**
     * @brief Tests that a read over a span depends on every overlapping prior write.
     *
     * A read of [0,64) follows two writers that each cover one half; stopping at the
     * first writer found would drop one RAW edge. The read must depend on both.
     */
    TEST(Small_DependencyTrackerTest, ReadDependsOnAllOverlappingWrites)
    {
        DependencyTracker tracker;
        auto w_lo = make_sushi<Node>();
        auto w_hi = make_sushi<Node>();
        auto rd   = make_sushi<Node>();

        const GlobalHandle base = TestSupport::made_up_handle(1);
        tracker.resolve(w_lo.get(), BufferRegion{base, 0, 32}, true);
        tracker.resolve(w_hi.get(), BufferRegion{base, 32, 32}, true);
        tracker.resolve(rd.get(),   BufferRegion{base, 0, 64}, false);

        EXPECT_EQ(in_degree_of(rd), 2)
            << "A read spanning both halves must depend on both half-writers (RAW).";

        tracker.reset();
    }

    /**
     * @brief Tests that the write walk does not stop at a partially-covering writer.
     *
     * History: a read of [0,16), then a write of [16,32), then a write of [0,32). The
     * middle writer overlaps the final write but does not cover its [0,16) part, and
     * it does not depend on the earlier read. Stopping the walk there would drop the
     * WAR edge to the read and silently race. The final write must depend on both.
     */
    TEST(Small_DependencyTrackerTest, WriteWalkContinuesPastPartialWriter)
    {
        DependencyTracker tracker;
        auto rd = make_sushi<Node>();
        auto wp = make_sushi<Node>();
        auto w  = make_sushi<Node>();

        const GlobalHandle base = TestSupport::made_up_handle(1);
        tracker.resolve(rd.get(), BufferRegion{base, 0, 16}, false);
        tracker.resolve(wp.get(), BufferRegion{base, 16, 16}, true);
        tracker.resolve(w.get(),  BufferRegion{base, 0, 32}, true);

        EXPECT_EQ(in_degree_of(w), 2)
            << "The covering write must order after both the partial writer and the read.";

        tracker.reset();
    }

    /**
     * @brief Tests that distinct allocations never serialize.
     *
     * Two writers to different base allocations must stay parallel even if their
     * byte offsets coincide — overlap requires the same base.
     */
    TEST(Small_DependencyTrackerTest, DistinctAllocationsAreParallel)
    {
        DependencyTracker tracker;
        auto w1 = make_sushi<Node>();
        auto w2 = make_sushi<Node>();

        const GlobalHandle base_a = TestSupport::made_up_handle(1);
        const GlobalHandle base_b = TestSupport::made_up_handle(2);
        tracker.resolve(w1.get(), BufferRegion{base_a, 0, 32}, true);
        tracker.resolve(w2.get(), BufferRegion{base_b, 0, 32}, true);

        EXPECT_EQ(in_degree_of(w2), 0)
            << "Writes to different allocations must never be ordered.";

        tracker.reset();
    }

    namespace
    {
        /** @brief Returns a made-up handle other than @p first that falls in the same shard. */
        GlobalHandle handle_sharing_shard(const DependencyTracker& tracker, GlobalHandle first)
        {
            std::uintptr_t id = 1000;
            while (tracker.shard_of(TestSupport::made_up_handle(id)) != tracker.shard_of(first))
                ++id;
            return TestSupport::made_up_handle(id);
        }

        /** @brief Resolves @p count whole-buffer writes of fresh nodes into @p nodes. */
        void resolve_whole_writes(DependencyTracker& tracker, GlobalHandle base,
                                  std::vector<sushi_ptr<Node>>& nodes)
        {
            for (auto& node : nodes)
            {
                node = make_sushi<Node>();
                tracker.resolve(node.get(), SushiRuntime::BufferRegion(base), true);
            }
        }

        /** @brief Resolves every node of each slice on its own thread, all at once. */
        void resolve_from_threads(DependencyTracker& tracker, GlobalHandle base,
                                  std::vector<std::vector<sushi_ptr<Node>>>& slices)
        {
            std::vector<std::thread> threads;
            for (auto& slice : slices)
                threads.emplace_back([&tracker, base, &slice] { resolve_whole_writes(tracker, base, slice); });
            for (auto& thread : threads)
                thread.join();
        }

        /** @brief Sums the in-degrees of every node of every slice. */
        int sum_in_degrees(const std::vector<std::vector<sushi_ptr<Node>>>& slices)
        {
            int sum = 0;
            for (const auto& slice : slices)
                for (const auto& node : slice)
                    sum += in_degree_of(node);
            return sum;
        }

        /** @brief Returns a made-up handle whose shard differs from the shard of @p first. */
        GlobalHandle handle_in_other_shard(const DependencyTracker& tracker, GlobalHandle first)
        {
            std::uintptr_t id = 1000;
            while (tracker.shard_of(TestSupport::made_up_handle(id)) == tracker.shard_of(first))
                ++id;
            return TestSupport::made_up_handle(id);
        }

        /** @brief Describes one access of a recorded sequence by the index of its node. */
        struct RecordedAccess
        {
            std::size_t node;     /**< Index of the node in the sequence's node list. */
            BufferRegion region;  /**< The region accessed. */
            bool is_write;        /**< True for a write. */
        };

        /** @brief Holds edges as (predecessor, successor) pairs of node indices. */
        using Edges = std::set<std::pair<std::size_t, std::size_t>>;

        /**
         * @brief Returns the edges of the chain walk the tracker used before its index.
         *
         * The reference: newest first, an overlapping access orders the new one, and the walk
         * stops at the first earlier write that contains the new region; a read sees writes only.
         */
        Edges chain_walk_edges(const std::vector<RecordedAccess>& accesses)
        {
            Edges edges;
            for (std::size_t now = 0; now < accesses.size(); ++now)
            {
                for (std::size_t earlier = now; earlier-- > 0;)
                {
                    const RecordedAccess& before = accesses[earlier];
                    const RecordedAccess& access = accesses[now];
                    if (!access.is_write && !before.is_write)
                        continue;
                    if (!before.region.overlaps(access.region))
                        continue;
                    if (before.node != access.node)
                        edges.emplace(before.node, access.node);
                    if (before.is_write && before.region.contains(access.region))
                        break;
                }
            }
            return edges;
        }

        /** @brief Returns the edges the tracker added between the nodes of a list. */
        Edges tracker_edges(const std::vector<sushi_ptr<Node>>& nodes)
        {
            std::map<const Node*, std::size_t> index_of;
            for (std::size_t i = 0; i < nodes.size(); ++i)
                index_of[nodes[i].get()] = i;

            Edges edges;
            for (std::size_t i = 0; i < nodes.size(); ++i)
            {
                const Node& node = *nodes[i];
                const std::int32_t inline_count = std::min(
                    node.inline_successor_count.load(std::memory_order_relaxed), Node::K_MAX_INLINE_SUCCESSORS);
                for (std::int32_t k = 0; k < inline_count; ++k)
                    edges.emplace(i, index_of.at(node.inline_successors[k]));
                for (auto* spill = node.successor_list.load(std::memory_order_relaxed); spill; spill = spill->next)
                    edges.emplace(i, index_of.at(spill->target));
            }
            return edges;
        }

        /** @brief Draws a sequence of whole, tail, empty and partial accesses on two buffers. */
        std::vector<RecordedAccess> random_sequence(std::mt19937& rng, std::size_t length,
                                                    GlobalHandle a, GlobalHandle b)
        {
            std::vector<RecordedAccess> accesses;
            std::size_t node = 0;
            for (std::size_t i = 0; i < length; ++i)
            {
                // One access in five belongs to the node of the access before it.
                if (i > 0 && rng() % 5 != 0)
                    ++node;
                const GlobalHandle base = rng() % 2 == 0 ? a : b;
                const unsigned shape = rng() % 20;
                const BufferRegion region =
                    shape < 3 ? BufferRegion(base)
                    : shape < 5 ? BufferRegion{base, rng() % 24, BufferRegion::K_WHOLE}
                    : shape < 6 ? BufferRegion{base, rng() % 24, 0}
                    : BufferRegion{base, rng() % 24, 1 + rng() % 16};
                accesses.push_back({node, region, rng() % 2 == 0});
            }
            return accesses;
        }

        /** @brief Returns the first seed whose edges differ from the chain walk, or none. */
        std::optional<unsigned> first_mismatching_seed(DependencyTracker& tracker, unsigned seeds,
                                                       std::size_t length)
        {
            const GlobalHandle a = TestSupport::made_up_handle(1);
            const GlobalHandle b = handle_sharing_shard(tracker, a);
            for (unsigned seed = 0; seed < seeds; ++seed)
            {
                std::mt19937 rng(seed);
                const std::vector<RecordedAccess> accesses = random_sequence(rng, length, a, b);
                std::vector<sushi_ptr<Node>> nodes(accesses.back().node + 1);
                for (auto& node : nodes)
                    node = make_sushi<Node>();
                for (const RecordedAccess& access : accesses)
                    tracker.resolve(nodes[access.node].get(), access.region, access.is_write);

                const bool equal = tracker_edges(nodes) == chain_walk_edges(accesses);
                tracker.reset();
                if (!equal)
                    return seed;
            }
            return std::nullopt;
        }

        /** @brief Writes one 64-byte tile per node, in a seeded shuffled order. */
        void resolve_shuffled_tiles(DependencyTracker& tracker, GlobalHandle base,
                                    std::vector<sushi_ptr<Node>>& nodes)
        {
            std::vector<std::size_t> order(nodes.size());
            std::iota(order.begin(), order.end(), std::size_t{0});
            std::shuffle(order.begin(), order.end(), std::mt19937(7));
            for (std::size_t tile : order)
            {
                nodes[tile] = make_sushi<Node>();
                tracker.resolve(nodes[tile].get(), BufferRegion{base, tile * 64, 64}, true);
            }
        }

        /** @brief Writes one 64-byte tile per node of a slice, numbered from @p first_tile. */
        void resolve_tile_slice(DependencyTracker& tracker, GlobalHandle base,
                                std::vector<sushi_ptr<Node>>& slice, std::size_t first_tile)
        {
            for (std::size_t k = 0; k < slice.size(); ++k)
            {
                slice[k] = make_sushi<Node>();
                tracker.resolve(slice[k].get(), BufferRegion{base, (first_tile + k) * 64, 64}, true);
            }
        }

        /** @brief Writes every slice's tiles on its own thread, all at once, no two tiles alike. */
        void resolve_tiles_from_threads(DependencyTracker& tracker, GlobalHandle base,
                                        std::vector<std::vector<sushi_ptr<Node>>>& slices)
        {
            std::vector<std::thread> threads;
            std::size_t first_tile = 0;
            for (auto& slice : slices)
            {
                threads.emplace_back([&tracker, base, &slice, first_tile]
                                     { resolve_tile_slice(tracker, base, slice, first_tile); });
                first_tile += slice.size();
            }
            for (auto& thread : threads)
                thread.join();
        }
    }

    /** @brief Tests that resetting a tracker that never resolved leaves it empty and usable. */
    TEST(Small_DependencyTrackerTest, ResetOfEmptyTrackerKeepsItEmpty)
    {
        DependencyTracker tracker;
        tracker.reset();

        EXPECT_EQ(tracker.access_count(), 0u);
        EXPECT_EQ(tracker.block_count(), 2u) << "Each record list starts with one block.";
    }

    /** @brief Tests that a filled tracker forgets its history on reset and orders anew. */
    TEST(Small_DependencyTrackerTest, ResetOfFilledTrackerForgetsHistory)
    {
        DependencyTracker tracker;
        auto writer = make_sushi<Node>();
        auto reader = make_sushi<Node>();
        auto later_writer = make_sushi<Node>();
        const GlobalHandle p = TestSupport::made_up_handle(1);

        tracker.resolve(writer.get(), SushiRuntime::BufferRegion(p), true);
        EXPECT_EQ(tracker.access_count(), 1u);
        tracker.reset();
        tracker.resolve(reader.get(), SushiRuntime::BufferRegion(p), false);
        tracker.resolve(later_writer.get(), SushiRuntime::BufferRegion(p), true);

        EXPECT_EQ(tracker.access_count(), 2u);
        EXPECT_EQ(in_degree_of(reader), 0) << "The write before reset() must be forgotten.";
        EXPECT_EQ(in_degree_of(later_writer), 1) << "History after reset() must order as before.";
    }

    /** @brief Tests that a second fill of the same size after reset() allocates no block. */
    TEST(Small_DependencyTrackerTest, SecondFillAfterResetAllocatesNoBlock)
    {
        DependencyTracker tracker;
        std::vector<sushi_ptr<Node>> first(200);
        std::vector<sushi_ptr<Node>> second(200);
        const GlobalHandle p = TestSupport::made_up_handle(1);

        resolve_whole_writes(tracker, p, first);
        const std::size_t blocks_after_first = tracker.block_count();
        tracker.reset();
        resolve_whole_writes(tracker, p, second);

        EXPECT_EQ(blocks_after_first, 5u) << "200 accesses take four blocks, one buffer one block.";
        EXPECT_EQ(tracker.block_count(), blocks_after_first);
    }

    /**
     * @brief Tests that whole and partial accesses of two buffers in one shard order as alone.
     *
     * The expected in-degrees follow from the RAW, WAR and WAW rules by hand.
     */
    TEST(Small_DependencyTrackerTest, BuffersSharingAShardKeepTheirOwnPredecessors)
    {
        DependencyTracker tracker;
        const GlobalHandle a = TestSupport::made_up_handle(1);
        const GlobalHandle b = handle_sharing_shard(tracker, a);
        auto n1 = make_sushi<Node>();
        auto n2 = make_sushi<Node>();
        auto n3 = make_sushi<Node>();
        auto n4 = make_sushi<Node>();
        auto n5 = make_sushi<Node>();
        auto n6 = make_sushi<Node>();
        auto n7 = make_sushi<Node>();
        auto n8 = make_sushi<Node>();

        tracker.resolve(n1.get(), BufferRegion(a), true);          // whole write of a
        tracker.resolve(n2.get(), BufferRegion{b, 0, 32}, true);   // partial write of b
        tracker.resolve(n3.get(), BufferRegion{a, 0, 16}, false);  // after n1
        tracker.resolve(n4.get(), BufferRegion{a, 8, 16}, true);   // after n3, n1
        tracker.resolve(n5.get(), BufferRegion(b), false);         // after n2
        tracker.resolve(n6.get(), BufferRegion(b), true);          // after n5, n2
        tracker.resolve(n7.get(), BufferRegion(a), false);         // after n4, n1
        tracker.resolve(n8.get(), BufferRegion{b, 4, 4}, false);   // after n6

        EXPECT_EQ(in_degree_of(n1), 0);
        EXPECT_EQ(in_degree_of(n2), 0);
        EXPECT_EQ(in_degree_of(n3), 1);
        EXPECT_EQ(in_degree_of(n4), 2);
        EXPECT_EQ(in_degree_of(n5), 1);
        EXPECT_EQ(in_degree_of(n6), 2);
        EXPECT_EQ(in_degree_of(n7), 2);
        EXPECT_EQ(in_degree_of(n8), 1);
    }

    /**
     * @brief Tests that whole-buffer writes resolved from eight threads at once form one chain.
     *
     * Each write covers the buffer, so each is ordered after exactly the write before it.
     */
    TEST(Medium_DependencyTrackerTest, ConcurrentWholeWritesFormOneChain)
    {
        DependencyTracker tracker;
        const GlobalHandle p = TestSupport::made_up_handle(1);
        std::vector<std::vector<sushi_ptr<Node>>> slices(8, std::vector<sushi_ptr<Node>>(500));

        resolve_from_threads(tracker, p, slices);

        EXPECT_EQ(tracker.access_count(), 4000u);
        EXPECT_EQ(sum_in_degrees(slices), 3999) << "Every write but the first has one predecessor.";
    }

    /** @brief Tests that reset() forgets a buffer's shard even when its record is reused elsewhere. */
    TEST(Small_DependencyTrackerTest, ResetLeavesNoStaleHistoryInAnyShard)
    {
        DependencyTracker tracker;
        const GlobalHandle a = TestSupport::made_up_handle(1);
        const GlobalHandle b = handle_in_other_shard(tracker, a);
        auto old_writer = make_sushi<Node>();
        auto b_writer = make_sushi<Node>();
        auto a_reader = make_sushi<Node>();
        auto b_reader = make_sushi<Node>();

        tracker.resolve(old_writer.get(), BufferRegion(a), true);
        tracker.reset();
        tracker.resolve(b_writer.get(), BufferRegion(b), true);   // takes the record a held
        tracker.resolve(a_reader.get(), BufferRegion(a), false);
        tracker.resolve(b_reader.get(), BufferRegion(b), false);

        EXPECT_EQ(in_degree_of(a_reader), 0) << "The write of a before reset() must be forgotten.";
        EXPECT_EQ(in_degree_of(b_reader), 1) << "The read of b must follow the write of b.";
    }

    /**
     * @brief Tests that the index orders every node after the set the chain walk gives.
     *
     * Two thousand seeded sequences of whole, tail, empty and partial reads and writes on two
     * buffers of one shard are compared edge by edge with chain_walk_edges().
     */
    TEST(Small_DependencyTrackerTest, RandomSequencesMatchTheChainWalk)
    {
        DependencyTracker tracker;
        const std::optional<unsigned> mismatch = first_mismatching_seed(tracker, 2000, 24);

        EXPECT_FALSE(mismatch.has_value()) << "Seed " << mismatch.value_or(0u) << " differs.";
    }

    /** @brief Tests that 1024 disjoint tiles of one buffer add no edge and walk no history. */
    TEST(Small_DependencyTrackerTest, DisjointTilesExamineLogarithmicallyManyEntries)
    {
        DependencyTracker tracker;
        std::vector<sushi_ptr<Node>> tiles(1024);
        resolve_shuffled_tiles(tracker, TestSupport::made_up_handle(1), tiles);

        EXPECT_EQ(sum_in_degrees({tiles}), 0);
        EXPECT_LT(tracker.visit_count(), 8u * 1024u * 10u)
            << "A walk of the history would examine 1024 * 1023 / 2 = 523776 entries.";
    }

    /** @brief Tests that tiles resolved from eight threads stay parallel and a whole read waits on all. */
    TEST(Medium_DependencyTrackerTest, ConcurrentTilesStayParallelAndAWholeReadWaitsForAll)
    {
        DependencyTracker tracker;
        const GlobalHandle p = TestSupport::made_up_handle(1);
        std::vector<std::vector<sushi_ptr<Node>>> slices(8, std::vector<sushi_ptr<Node>>(500));
        auto reader = make_sushi<Node>();

        resolve_tiles_from_threads(tracker, p, slices);
        tracker.resolve(reader.get(), BufferRegion(p), false);

        EXPECT_EQ(sum_in_degrees(slices), 0);
        EXPECT_EQ(in_degree_of(reader), 4000);
    }
    /**
     * @brief Tests that two nodes whose accesses interleave across two buffers form no cycle.
     *
     * A reads x and writes y, B reads y and writes x, and the four accesses arrive interleaved as
     * two recording threads can deliver them. A was placed first, so the one edge runs from A to B.
     */
    TEST(Small_DependencyTrackerTest, InterleavedNodesOnTwoBuffersFormNoCycle)
    {
        DependencyTracker tracker;
        auto a = make_sushi<Node>();
        auto b = make_sushi<Node>();
        const GlobalHandle x = TestSupport::made_up_handle(1);
        const GlobalHandle y = TestSupport::made_up_handle(2);

        {
            DependencyTracker::NodePlacement place_a(tracker);
            DependencyTracker::NodePlacement place_b(tracker);
            place_a.resolve(a.get(), BufferRegion(x), false);
            place_b.resolve(b.get(), BufferRegion(y), false);
            place_a.resolve(a.get(), BufferRegion(y), true);
            place_b.resolve(b.get(), BufferRegion(x), true);
        }

        EXPECT_EQ(in_degree_of(a), 0) << "A was placed first, so nothing orders it.";
        EXPECT_EQ(in_degree_of(b), 1) << "B waits on A once, for both buffers.";
    }

    /** @brief Tests that a node placed first but reaching a buffer second still precedes the other. */
    TEST(Small_DependencyTrackerTest, EarlierPlacedNodeArrivingLateBecomesThePredecessor)
    {
        DependencyTracker tracker;
        auto writer = make_sushi<Node>();
        auto reader = make_sushi<Node>();
        const GlobalHandle x = TestSupport::made_up_handle(1);

        {
            DependencyTracker::NodePlacement place_writer(tracker);
            DependencyTracker::NodePlacement place_reader(tracker);
            place_reader.resolve(reader.get(), BufferRegion(x), false);
            place_writer.resolve(writer.get(), BufferRegion(x), true);
        }

        EXPECT_EQ(in_degree_of(writer), 0);
        EXPECT_EQ(in_degree_of(reader), 1) << "The read placed after the write must wait for it (RAW).";
    }

    /** @brief Tests that edges from one node added from eight threads are each recorded once. */
    TEST(Medium_DependencyTrackerTest, ConcurrentEdgesFromOneNodeAreEachRecordedOnce)
    {
        DependencyTracker tracker;
        auto hub = make_sushi<Node>();
        auto shared = make_sushi<Node>();
        std::vector<std::vector<sushi_ptr<Node>>> slices(8, std::vector<sushi_ptr<Node>>(500));
        for (auto& slice : slices)
            for (auto& node : slice)
                node = make_sushi<Node>();

        std::vector<std::thread> threads;
        for (auto& slice : slices)
            threads.emplace_back([&tracker, &hub, &shared, &slice]
            {
                for (auto& node : slice)
                {
                    tracker.add_dependency(hub.get(), node.get());
                    tracker.add_dependency(hub.get(), shared.get());
                }
            });
        for (auto& thread : threads)
            thread.join();

        std::vector<sushi_ptr<Node>> all{hub, shared};
        for (const auto& slice : slices)
            all.insert(all.end(), slice.begin(), slice.end());
        EXPECT_EQ(in_degree_of(shared), 1);
        EXPECT_EQ(sum_in_degrees(slices), 4000);
        EXPECT_EQ(tracker_edges(all).size(), 4001u) << "Every edge is linked once, none lost.";
    }
    /** @brief Tests that a read inside a write whose end overflows a size waits for the write. */
    TEST(Small_DependencyTrackerTest, ReadInsideAWriteWhoseEndOverflowsDependsOnIt)
    {
        DependencyTracker tracker;
        auto writer = make_sushi<Node>();
        auto reader = make_sushi<Node>();
        const GlobalHandle base = TestSupport::made_up_handle(1);

        tracker.resolve(writer.get(), BufferRegion{base, 16, BufferRegion::K_WHOLE - 8}, true);
        tracker.resolve(reader.get(), BufferRegion{base, 20, 4}, false);

        EXPECT_EQ(in_degree_of(reader), 1) << "The read lies inside the write (RAW).";
    }
} // namespace DependencyTrackerTests
