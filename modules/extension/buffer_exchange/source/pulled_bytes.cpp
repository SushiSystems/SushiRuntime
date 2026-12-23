/**************************************************************************/
/* pulled_bytes.cpp                                                       */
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
 * @file pulled_bytes.cpp
 * @brief Defines PulledBytes.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "pulled_bytes.hpp"

#include <algorithm>
#include <cstring>
#include <optional>

namespace SushiRuntime
{
    namespace Distributed
    {
        PulledBytes::PulledBytes(const SharedBuffers& buffers, const TaskRoutes& routes,
                                 CopyBlocks& blocks, PeerID worker, GlobalHandle id,
                                 std::uint32_t version)
            : buffers_(buffers), routes_(routes), blocks_(blocks), worker_(worker)
        {
            wanted_.id = id;
            wanted_.version = version;
            if (has_reader())
                wanted_.size_bytes = input_->handle.size_bytes;
        }

        bool PulledBytes::take(span<std::byte> out)
        {
            // Bytes copied ahead go out only while a task still wants them.
            if (!has_reader())
                return false;
            do
            {
                if (ahead_.empty() && !read_ahead(out.size()))
                    return false;
                if (ahead_.empty())
                {
                    const bool is_copied = copy(out);
                    offset_ += out.size();
                    return is_copied;
                }
                const std::size_t length = std::min(out.size(), ahead_.size());
                std::memcpy(out.data(), ahead_.data(), length);
                ahead_ = ahead_.subspan(length);
                out = out.subspan(length);
                offset_ += length;
            } while (!out.empty());
            return true;
        }

        bool PulledBytes::has_reader()
        {
            if (reader_ != nullptr && reader_->is_open())
                return true;
            reader_ = routes_.find_reader(worker_, wanted_.id, wanted_.version);
            input_ = reader_ == nullptr ? nullptr
                                        : reader_->input_of(worker_, wanted_.id, wanted_.version);
            return input_ != nullptr;
        }

        bool PulledBytes::copy(span<std::byte> out)
        {
            while (has_reader())
            {
                const std::optional<BufferAccessStatus> status =
                    reader_->read(buffers_, *input_, offset_, out);
                if (status.has_value())
                    return *status == BufferAccessStatus::Ok;
            }
            return false;
        }

        bool PulledBytes::read_ahead(std::size_t next)
        {
            const std::uint64_t left = wanted_.size_bytes - offset_;
            if (left <= next)
                return true;
            if (block_.bytes().empty())
                block_ = blocks_.take(left);
            const span<std::byte> block = block_.bytes();
            if (block.size() <= next)
                return true;

            const span<std::byte> read = block.first(
                static_cast<std::size_t>(std::min<std::uint64_t>(left, block.size())));
            if (!copy(read))
                return false;
            ahead_ = read;
            return true;
        }
    } // namespace Distributed
} // namespace SushiRuntime
