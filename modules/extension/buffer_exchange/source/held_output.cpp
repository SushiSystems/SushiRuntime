/**************************************************************************/
/* held_output.cpp                                                        */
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
 * @file held_output.cpp
 * @brief Defines HeldOutput.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "held_output.hpp"

#include <cstdint>
#include <cstring>
#include <new>

#include <SushiRuntime/log/logger.hpp>

#include <SushiRuntime/buffer_exchange/buffer_exchange_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        HeldOutput::HeldOutput(GlobalHandle id, std::size_t device, const ByteRuns& runs) noexcept
            : id_(id), device_(device), runs_(runs)
        {

        }

        BufferAccessStatus HeldOutput::take(SharedBuffers& /*buffers*/, const OutputPiece& piece)
        {
            if (piece.bytes.empty())
                return BufferAccessStatus::Ok;
            if (!has_room())
                return BufferAccessStatus::Failed;
            std::memcpy(held_.get() + filled_, piece.bytes.data(), piece.bytes.size());
            filled_ += piece.bytes.size();
            return BufferAccessStatus::Ok;
        }

        void HeldOutput::start_over() noexcept
        {
            filled_ = 0;
        }

        bool HeldOutput::settle(SharedBuffers& buffers) const
        {
            if (held_ == nullptr)
                return true;
            const std::size_t length = static_cast<std::size_t>(runs_.run_length);
            for (std::uint64_t run = 0; run < runs_.run_count; ++run)
            {
                const span<const std::byte> bytes(held_.get() + run * length, length);
                if (buffers.write(id_, runs_.run_start(run), bytes, device_) !=
                    BufferAccessStatus::Ok)
                    return false;
            }
            return true;
        }

        bool HeldOutput::has_room() noexcept
        {
            if (held_ != nullptr)
                return true;
            const std::uint64_t bytes = runs_.bytes();
            held_.reset(new (std::nothrow) std::byte[static_cast<std::size_t>(bytes)]);
            if (held_ != nullptr)
                return true;
            SR_LOG_WARN(K_BUFFER_EXCHANGE_LOG_CATEGORY,
                        "no host memory for the {} bytes a task updates of buffer {}; the output is "
                        "dropped and the task runs again",
                        bytes, id_.to_low_word());
            return false;
        }
    } // namespace Distributed
} // namespace SushiRuntime
