/**************************************************************************/
/* record_blocks.hpp                                                      */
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
 * @file record_blocks.hpp
 * @brief Declares RecordBlocks, a lock-free list of record blocks that is rewound, not freed.
 * @author Mustafa Garip
 * @see modules/foundation/record_blocks/README.md
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>

namespace SushiRuntime
{
    namespace Internal
    {
        /**
         * @brief Hands out records of one type from blocks of 64, without a lock.
         * @tparam T A default-constructible record that the caller overwrites on each obtain().
         * @see modules/foundation/record_blocks/README.md
         */
        template <typename T>
        class RecordBlocks final
        {
            public:
                /** @brief Number of records one block holds. */
                static constexpr std::size_t K_BLOCK_SIZE = 64;

                /** @brief Constructs the list with its first block. */
                RecordBlocks() : first_(new Block), current_(first_)
                {

                }

                RecordBlocks(const RecordBlocks&) = delete;
                RecordBlocks& operator=(const RecordBlocks&) = delete;
                RecordBlocks(RecordBlocks&&) = delete;
                RecordBlocks& operator=(RecordBlocks&&) = delete;

                /** @brief Frees every block the list holds. */
                ~RecordBlocks()
                {
                    Block* block = first_;
                    while (block)
                    {
                        Block* next = block->next.load(std::memory_order_relaxed);
                        delete block;
                        block = next;
                    }
                }

                /**
                 * @brief Returns a record no other caller holds until the next rewind().
                 * @return A record whose fields keep the values of its last use.
                 */
                [[nodiscard]] T* obtain()
                {
                    Block* block = current_.load(std::memory_order_acquire);
                    for (;;)
                    {
                        const std::size_t index = block->used.fetch_add(1, std::memory_order_relaxed);
                        if (index < K_BLOCK_SIZE)
                            return &block->records[index];

                        block = next_block(block);
                    }
                }

                /**
                 * @brief Makes every record of every block available again, keeping the blocks.
                 * @pre No call to obtain() runs, and no record handed out is read again.
                 */
                void rewind() noexcept
                {
                    for (Block* block = first_; block; block = block->next.load(std::memory_order_relaxed))
                        block->used.store(0, std::memory_order_relaxed);
                    current_.store(first_, std::memory_order_relaxed);
                }

                /**
                 * @brief Calls @p visit on every record handed out since the last rewind(), in order.
                 * @pre No call to obtain() runs.
                 */
                template <typename Visit>
                void for_each(Visit&& visit)
                {
                    for (Block* block = first_; block; block = block->next.load(std::memory_order_relaxed))
                    {
                        const std::size_t used = block->used.load(std::memory_order_relaxed);
                        const std::size_t count = used < K_BLOCK_SIZE ? used : K_BLOCK_SIZE;
                        for (std::size_t index = 0; index < count; ++index)
                            visit(block->records[index]);
                        if (count < K_BLOCK_SIZE)
                            return;
                    }
                }

                /** @brief Returns the number of blocks the list has allocated. */
                [[nodiscard]] std::size_t block_count() const noexcept
                {
                    return block_count_.load(std::memory_order_relaxed);
                }

            private:
                /** @brief Holds one block of records and its fill index. */
                struct Block
                {
                    std::array<T, K_BLOCK_SIZE> records{};   /**< The records handed out in order. */
                    std::atomic<std::size_t> used{0};        /**< Records claimed; may pass the size. */
                    std::atomic<Block*> next{nullptr};       /**< The block that follows, or none. */
                };

                /**
                 * @brief Returns the block after a full one, allocating it if no thread has.
                 * @return The next block, which every racing caller agrees on.
                 */
                Block* next_block(Block* full)
                {
                    Block* next = full->next.load(std::memory_order_acquire);
                    if (!next)
                    {
                        Block* fresh = new Block;
                        if (full->next.compare_exchange_strong(next, fresh, std::memory_order_acq_rel,
                                                               std::memory_order_acquire))
                        {
                            next = fresh;
                            block_count_.fetch_add(1, std::memory_order_relaxed);
                        }
                        else
                        {
                            delete fresh;
                        }
                    }

                    // A failed exchange means another caller already moved current_ forward.
                    current_.compare_exchange_strong(full, next, std::memory_order_acq_rel,
                                                     std::memory_order_relaxed);
                    return next;
                }

                Block* first_;                               /**< The first block; never changes. */
                std::atomic<Block*> current_;                /**< The block obtain() fills now. */
                std::atomic<std::size_t> block_count_{1};    /**< Blocks allocated, first included. */
        };
    } // namespace Internal
} // namespace SushiRuntime
