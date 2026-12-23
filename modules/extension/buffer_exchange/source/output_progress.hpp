/**************************************************************************/
/* output_progress.hpp                                                    */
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
 * @file output_progress.hpp
 * @brief Declares OutputProgress, how far one output has come through the runs its worker sends.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstdint>
#include <optional>

#include <SushiRuntime/machine/byte_runs.hpp>

#include <SushiRuntime/buffer_exchange/chunk_status.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Accepts the bytes of an output's runs in run order, each run from its first byte.
         *
         * The first bytes of the first run are always accepted and start the output over. It has no
         * lock of its own.
         */
        class OutputProgress final
        {
            public:
                /** @brief Expects the first byte of the first of @p runs. */
                explicit OutputProgress(const ByteRuns& runs) noexcept;

                /**
                 * @brief Judges a chunk of @p length bytes at @p offset and moves nothing.
                 * @param last Whether the chunk is flagged as the output's last.
                 * @return Applied or Completed for the next bytes of the runs; Gap for bytes inside
                 *         a run but out of order; Malformed for bytes outside the runs, or a flag
                 *         that does not say whether the runs end with the chunk.
                 */
                [[nodiscard]] ChunkStatus judge(std::uint64_t offset, std::uint64_t length,
                                                bool last) const noexcept;

                /**
                 * @brief Moves past a chunk whose bytes are in place.
                 * @pre judge() answered Applied or Completed for the chunk, and nothing moved
                 *      since.
                 */
                void pass(std::uint64_t offset, std::uint64_t length) noexcept;

                /** @brief Expects the first byte of the first run again. */
                void start_over() noexcept;

                /** @brief Returns whether every run came through; true at once with no run. */
                [[nodiscard]] bool is_whole() const noexcept;

                /** @brief Returns the bytes the worker sends. */
                [[nodiscard]] const ByteRuns& runs() const noexcept;

                /**
                 * @brief Returns how many bytes of its run come after a chunk.
                 * @pre judge() answered Applied or Completed for the chunk.
                 */
                [[nodiscard]] std::uint64_t left_in_run(std::uint64_t offset,
                                                        std::uint64_t length) const noexcept;

            private:
                /** @brief Names the next byte expected. */
                struct Position
                {
                    std::uint64_t run = 0;    /**< The run of the byte; the run count once whole. */
                    std::uint64_t in_run = 0; /**< The bytes of that run already in place. */
                };

                /**
                 * @brief Returns the position after a chunk, or nothing when the chunk is not next.
                 */
                [[nodiscard]] std::optional<Position> after(std::uint64_t offset,
                                                            std::uint64_t length) const noexcept;

                /// @brief The bytes the worker sends.
                ByteRuns runs_;

                /// @brief The next byte expected.
                Position position_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
