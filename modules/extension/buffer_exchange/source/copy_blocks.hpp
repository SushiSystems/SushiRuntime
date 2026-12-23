/**************************************************************************/
/* copy_blocks.hpp                                                        */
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
 * @file copy_blocks.hpp
 * @brief Declares CopyBlocks, which hands out host memory for copies up to a total.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/buffer_exchange/copy_block_limits.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class CopyBlocks;

        /** @brief Owns the host memory of one transfer and gives it back at its end. */
        class CopyBlock final
        {
            public:
                /** @brief Builds a block of no bytes. */
                CopyBlock() noexcept = default;

                /** @brief Gives the memory back. */
                ~CopyBlock();

                CopyBlock(const CopyBlock&) = delete;
                CopyBlock& operator=(const CopyBlock&) = delete;

                /** @brief Takes the memory of @p other and leaves it with no bytes. */
                CopyBlock(CopyBlock&& other) noexcept;

                /** @brief Gives the memory back, then takes that of @p other. */
                CopyBlock& operator=(CopyBlock&& other) noexcept;

                /** @brief Returns the memory; empty when the block has none. */
                [[nodiscard]] span<std::byte> bytes() const noexcept
                {
                    return {memory_.get(), size_};
                }

            private:
                friend class CopyBlocks;

                /** @brief Owns @p size bytes that count towards the total of @p blocks. */
                CopyBlock(CopyBlocks& blocks, std::unique_ptr<std::byte[]> memory,
                          std::size_t size) noexcept;

                /// @brief Counts the memory; null when the block has none.
                CopyBlocks* blocks_ = nullptr;

                /// @brief The memory; null when the block has none.
                std::unique_ptr<std::byte[]> memory_;

                /// @brief The bytes of memory_.
                std::size_t size_ = 0;
        };

        /** @brief Hands out blocks and counts what they hold; any thread may call it. */
        class CopyBlocks final
        {
            public:
                /** @brief Counts from nothing. */
                explicit CopyBlocks(const CopyBlockLimits& limits) noexcept;

                /**
                 * @brief Returns a block for a copy of up to @p wanted bytes.
                 * @return A block of @p wanted bytes or of the limit of one copy, whichever is less;
                 *         one of no bytes when the total is reached or the host has no memory.
                 */
                [[nodiscard]] CopyBlock take(std::uint64_t wanted) noexcept;

            private:
                friend class CopyBlock;

                /** @brief Counts @p bytes as given back. */
                void give_back(std::size_t bytes) noexcept;

                /// @brief The most bytes of one block and of all.
                const CopyBlockLimits limits_;

                /// @brief The bytes of the blocks that live.
                std::atomic<std::size_t> held_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
