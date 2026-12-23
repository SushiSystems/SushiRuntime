/**************************************************************************/
/* copy_blocks.cpp                                                        */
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
 * @file copy_blocks.cpp
 * @brief Defines CopyBlock and CopyBlocks.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "copy_blocks.hpp"

#include <algorithm>
#include <new>
#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        CopyBlock::CopyBlock(CopyBlocks& blocks, std::unique_ptr<std::byte[]> memory,
                             std::size_t size) noexcept
            : blocks_(&blocks), memory_(std::move(memory)), size_(size)
        {

        }

        CopyBlock::~CopyBlock()
        {
            if (blocks_ != nullptr)
                blocks_->give_back(size_);
        }

        CopyBlock::CopyBlock(CopyBlock&& other) noexcept
            : blocks_(std::exchange(other.blocks_, nullptr)),
              memory_(std::move(other.memory_)),
              size_(std::exchange(other.size_, 0))
        {

        }

        CopyBlock& CopyBlock::operator=(CopyBlock&& other) noexcept
        {
            // The block taken in dies with the memory held here, and so gives it back.
            CopyBlock taken(std::move(other));
            std::swap(blocks_, taken.blocks_);
            std::swap(memory_, taken.memory_);
            std::swap(size_, taken.size_);
            return *this;
        }

        CopyBlocks::CopyBlocks(const CopyBlockLimits& limits) noexcept : limits_(limits)
        {

        }

        CopyBlock CopyBlocks::take(std::uint64_t wanted) noexcept
        {
            const std::size_t size =
                static_cast<std::size_t>(std::min<std::uint64_t>(wanted, limits_.block_bytes));
            if (size == 0)
                return CopyBlock();

            std::size_t held = held_.load(std::memory_order_relaxed);
            do
            {
                if (held > limits_.total_bytes || size > limits_.total_bytes - held)
                    return CopyBlock();
            } while (!held_.compare_exchange_weak(held, held + size, std::memory_order_relaxed));

            std::unique_ptr<std::byte[]> memory(new (std::nothrow) std::byte[size]);
            if (memory == nullptr)
            {
                give_back(size);
                return CopyBlock();
            }
            return CopyBlock(*this, std::move(memory), size);
        }

        void CopyBlocks::give_back(std::size_t bytes) noexcept
        {
            held_.fetch_sub(bytes, std::memory_order_relaxed);
        }
    } // namespace Distributed
} // namespace SushiRuntime
