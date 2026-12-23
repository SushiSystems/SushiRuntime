/**************************************************************************/
/* block_output.cpp                                                       */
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
 * @file block_output.cpp
 * @brief Defines BlockOutput.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "block_output.hpp"

#include <cstring>
#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        BlockOutput::BlockOutput(GlobalHandle id, std::size_t device, CopyBlocks& blocks) noexcept
            : id_(id), device_(device), blocks_(blocks)
        {

        }

        BufferAccessStatus BlockOutput::take(SharedBuffers& buffers, const OutputPiece& piece)
        {
            BufferAccessStatus status = BufferAccessStatus::Ok;
            if (filled_ + piece.bytes.size() > block_.bytes().size())
                status = write_block(buffers);
            if (status == BufferAccessStatus::Ok && !join(piece))
                status = buffers.write(id_, piece.offset, piece.bytes, device_);
            if (piece.run_left != 0)
                return status;

            if (status == BufferAccessStatus::Ok)
                status = write_block(buffers);
            block_ = CopyBlock();
            return status;
        }

        void BlockOutput::start_over() noexcept
        {
            block_ = CopyBlock();
            filled_ = 0;
        }

        bool BlockOutput::settle(SharedBuffers& /*buffers*/) const
        {
            return true;
        }

        bool BlockOutput::join(const OutputPiece& piece) noexcept
        {
            const std::size_t length = piece.bytes.size();
            if (filled_ == 0)
            {
                if (piece.run_left == 0)
                    return false;
                if (block_.bytes().empty())
                    block_ = blocks_.take(length + piece.run_left);
                if (length > block_.bytes().size())
                    return false;
                start_ = piece.offset;
            }
            std::memcpy(block_.bytes().data() + filled_, piece.bytes.data(), length);
            filled_ += length;
            return true;
        }

        BufferAccessStatus BlockOutput::write_block(SharedBuffers& buffers)
        {
            if (filled_ == 0)
                return BufferAccessStatus::Ok;
            const span<const std::byte> joined(block_.bytes().data(), std::exchange(filled_, 0));
            return buffers.write(id_, start_, joined, device_);
        }
    } // namespace Distributed
} // namespace SushiRuntime
