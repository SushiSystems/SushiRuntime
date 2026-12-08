/**************************************************************************/
/* test_record_blocks.cpp                                                 */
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
 * @file test_record_blocks.cpp
 * @brief Tests RecordBlocks: distinct records, growth by block and rewinding without freeing.
 * @see tests/engine/dependency_tracking/README.md
 * @author Mustafa Garip
 */

#include <set>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/record_blocks/record_blocks.hpp>

/** @brief Tests the lock-free record block list. */
namespace RecordBlocksTests
{
    using SushiRuntime::Internal::RecordBlocks;

    namespace
    {
        /** @brief Obtains @p count records and returns them in order. */
        std::vector<int*> obtain_records(RecordBlocks<int>& blocks, std::size_t count)
        {
            std::vector<int*> records(count);
            for (auto& record : records)
                record = blocks.obtain();
            return records;
        }

        /** @brief Obtains @p per_thread records on each of @p threads threads at once. */
        std::set<int*> obtain_from_threads(RecordBlocks<int>& blocks, std::size_t threads,
                                           std::size_t per_thread)
        {
            std::vector<std::vector<int*>> slices(threads);
            std::vector<std::thread> workers;
            for (auto& slice : slices)
                workers.emplace_back([&blocks, &slice, per_thread] { slice = obtain_records(blocks, per_thread); });
            for (auto& worker : workers)
                worker.join();

            std::set<int*> distinct;
            for (const auto& slice : slices)
                distinct.insert(slice.begin(), slice.end());
            return distinct;
        }

        /** @brief Returns the records for_each() visits, in order. */
        std::vector<int*> visited_records(RecordBlocks<int>& blocks)
        {
            std::vector<int*> visited;
            blocks.for_each([&visited](int& record) { visited.push_back(&record); });
            return visited;
        }
    }

    /** @brief Tests that for_each() visits exactly the records handed out, across blocks. */
    TEST(Small_RecordBlocksTest, ForEachVisitsTheRecordsHandedOut)
    {
        RecordBlocks<int> blocks;
        const auto handed_out = obtain_records(blocks, 70);

        EXPECT_EQ(visited_records(blocks), handed_out);
    }

    /** @brief Tests that for_each() after rewind() visits only the records handed out since. */
    TEST(Small_RecordBlocksTest, ForEachAfterRewindVisitsOnlyNewRecords)
    {
        RecordBlocks<int> blocks;
        const auto first = obtain_records(blocks, 130);
        blocks.rewind();
        const auto second = obtain_records(blocks, 3);

        EXPECT_EQ(visited_records(blocks), second);
    }

    /** @brief Tests that the 65th record opens a second block. */
    TEST(Small_RecordBlocksTest, SixtyFifthRecordOpensASecondBlock)
    {
        RecordBlocks<int> blocks;
        const auto first = obtain_records(blocks, 64);
        EXPECT_EQ(blocks.block_count(), 1u);

        const auto next = obtain_records(blocks, 1);
        EXPECT_EQ(blocks.block_count(), 2u);
    }

    /** @brief Tests that rewind() hands out the same records again and allocates no block. */
    TEST(Small_RecordBlocksTest, RewindReusesTheSameRecords)
    {
        RecordBlocks<int> blocks;
        const auto first = obtain_records(blocks, 130);
        blocks.rewind();
        const auto second = obtain_records(blocks, 130);

        EXPECT_EQ(first, second);
        EXPECT_EQ(blocks.block_count(), 3u);
    }

    /** @brief Tests that records obtained from eight threads at once are all distinct. */
    TEST(Medium_RecordBlocksTest, ConcurrentObtainsHandOutDistinctRecords)
    {
        RecordBlocks<int> blocks;
        const std::set<int*> distinct = obtain_from_threads(blocks, 8, 1000);

        EXPECT_EQ(distinct.size(), 8000u);
        EXPECT_EQ(blocks.block_count(), 125u) << "8000 records fill exactly 125 blocks of 64.";
    }
} // namespace RecordBlocksTests
