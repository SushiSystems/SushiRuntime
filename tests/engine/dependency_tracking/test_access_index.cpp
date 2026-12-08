/**************************************************************************/
/* test_access_index.cpp                                                  */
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
 * @file test_access_index.cpp
 * @brief Tests AccessIndex: which accesses a region visits, saturated ends and clearing.
 * @see tests/engine/dependency_tracking/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstdint>
#include <limits>
#include <set>

#include <gtest/gtest.h>

#include <SushiRuntime/region/buffer_region.hpp>

#include <SushiRuntime/dependency_tracking/access_index.hpp>

#include "support/made_up_handle.hpp"

/** @brief Tests the interval index of one buffer's accesses. */
namespace AccessIndexTests
{
    using SushiRuntime::BufferRegion;
    using SushiRuntime::Internal::Graph::AccessIndex;
    using SushiRuntime::Internal::Graph::AccessNode;

    namespace
    {
        /** @brief Inserts each region as an access whose sequence is its position. */
        template <std::size_t N>
        void insert_regions(AccessIndex& index, std::array<AccessNode, N>& entries,
                            const std::array<BufferRegion, N>& regions)
        {
            for (std::size_t i = 0; i < N; ++i)
            {
                entries[i].region = regions[i];
                entries[i].sequence = i;
                index.insert(&entries[i]);
            }
        }

        /** @brief Returns the sequences of the visited accesses that truly overlap @p region. */
        std::set<std::uint64_t> overlapping(const AccessIndex& index, const BufferRegion& region)
        {
            std::set<std::uint64_t> found;
            index.visit_overlapping(region, [&](const AccessNode& entry)
            {
                if (entry.region.overlaps(region))
                    found.insert(entry.sequence);
            });
            return found;
        }
    }

    /** @brief Tests that a query finds every overlapping access, a tail access included. */
    TEST(Small_AccessIndexTest, QueryFindsEveryOverlappingAccess)
    {
        const auto base = TestSupport::made_up_handle(1);
        AccessIndex index;
        std::array<AccessNode, 4> entries{};
        insert_regions(index, entries, std::array<BufferRegion, 4>{
            BufferRegion{base, 0, 16}, BufferRegion{base, 16, 16},
            BufferRegion{base, 40, 8}, BufferRegion{base, 64, BufferRegion::K_WHOLE}});

        EXPECT_EQ(overlapping(index, BufferRegion{base, 12, 8}), (std::set<std::uint64_t>{0, 1}));
        EXPECT_EQ(overlapping(index, BufferRegion{base, 100, 4}), (std::set<std::uint64_t>{3}));
        EXPECT_EQ(overlapping(index, BufferRegion{base, 32, 8}), (std::set<std::uint64_t>{}));
    }

    /** @brief Tests that a K_WHOLE length ends at the largest size. */
    TEST(Small_AccessIndexTest, WholeLengthEndsAtTheLargestSize)
    {
        const auto base = TestSupport::made_up_handle(1);

        EXPECT_EQ(AccessIndex::end_of(BufferRegion{base, 8, BufferRegion::K_WHOLE}),
                  std::numeric_limits<std::size_t>::max());
        EXPECT_EQ(AccessIndex::end_of(BufferRegion{base, 8, 4}), 12u);
    }

    /** @brief Tests that clear() leaves an index that finds nothing. */
    TEST(Small_AccessIndexTest, ClearForgetsEveryAccess)
    {
        const auto base = TestSupport::made_up_handle(1);
        AccessIndex index;
        std::array<AccessNode, 1> entries{};
        insert_regions(index, entries, std::array<BufferRegion, 1>{BufferRegion(base)});
        index.clear();

        EXPECT_TRUE(index.is_empty());
        EXPECT_EQ(overlapping(index, BufferRegion(base)), (std::set<std::uint64_t>{}));
    }
} // namespace AccessIndexTests
