/**************************************************************************/
/* pull_source.hpp                                                        */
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
 * @file pull_source.hpp
 * @brief Declares PullSource, the frames that answer one BUFFER_REQUEST.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/transport/transport.hpp>

#include "pulled_bytes.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Sends a buffer version in chunks and ends with the last one or BUFFER_ABORT. */
        class PullSource final : public FrameSource
        {
            public:
                /**
                 * @brief Builds the source of one buffer version.
                 * @param chunk_bytes Data bytes per chunk.
                 * @param chunks_sent Counts the chunks produced; outlives the source, as does
                 *        @p transfers_aborted, which counts the pulls ended by BUFFER_ABORT.
                 */
                PullSource(PulledBytes bytes, std::uint32_t chunk_bytes,
                           std::atomic<std::uint64_t>& chunks_sent,
                           std::atomic<std::uint64_t>& transfers_aborted);

                /** @brief Writes the next chunk, or BUFFER_ABORT when its bytes cannot be had. */
                [[nodiscard]] FrameSourceStatus next(OutboundFrame& frame) noexcept override;

            private:
                /** @brief Ends the stream with a BUFFER_ABORT frame. */
                [[nodiscard]] FrameSourceStatus abort(OutboundFrame& frame) noexcept;

                /// @brief The bytes of the chunks.
                PulledBytes bytes_;

                /// @brief Data bytes per chunk.
                const std::uint32_t chunk_bytes_;

                /// @brief The exchange's count of chunks produced.
                std::atomic<std::uint64_t>& chunks_sent_;

                /// @brief The exchange's count of pulls ended by BUFFER_ABORT.
                std::atomic<std::uint64_t>& transfers_aborted_;

                /// @brief The encoded fields in front of a chunk's data; capacity reused.
                std::vector<std::byte> prefix_;

                /// @brief Whether the final frame has been produced.
                bool finished_ = false;
        };
    } // namespace Distributed
} // namespace SushiRuntime
