/**************************************************************************/
/* output_progress.cpp                                                    */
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
 * @file output_progress.cpp
 * @brief Defines OutputProgress.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "output_progress.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Returns the last run that starts at or before a byte; it may lie past the run
             *        count.
             * @pre @p offset is not before the first run.
             */
            [[nodiscard]] std::uint64_t run_at(const ByteRuns& runs, std::uint64_t offset) noexcept
            {
                if (runs.run_count == 1 || runs.run_stride == 0)
                    return 0;
                return (offset - runs.start) / runs.run_stride;
            }

            /**
             * @brief Returns whether a chunk lies inside one run; an empty chunk fits an empty run
             *        only.
             */
            [[nodiscard]] bool fits_a_run(const ByteRuns& runs, std::uint64_t offset,
                                          std::uint64_t length) noexcept
            {
                if (runs.run_count == 0 || offset < runs.start || length > runs.run_length ||
                    (length == 0) != (runs.run_length == 0))
                    return false;
                const std::uint64_t run = run_at(runs, offset);
                return run < runs.run_count &&
                       offset - runs.run_start(run) <= runs.run_length - length;
            }
        } // namespace

        OutputProgress::OutputProgress(const ByteRuns& runs) noexcept : runs_(runs)
        {

        }

        ChunkStatus OutputProgress::judge(std::uint64_t offset, std::uint64_t length,
                                          bool last) const noexcept
        {
            if (!fits_a_run(runs_, offset, length))
                return ChunkStatus::Malformed;
            const std::optional<Position> next = after(offset, length);
            if (!next.has_value())
                return ChunkStatus::Gap;
            if (last != (next->run == runs_.run_count))
                return ChunkStatus::Malformed;
            return last ? ChunkStatus::Completed : ChunkStatus::Applied;
        }

        void OutputProgress::pass(std::uint64_t offset, std::uint64_t length) noexcept
        {
            position_ = after(offset, length).value_or(Position{});
        }

        void OutputProgress::start_over() noexcept
        {
            position_ = Position{};
        }

        bool OutputProgress::is_whole() const noexcept
        {
            return position_.run == runs_.run_count;
        }

        const ByteRuns& OutputProgress::runs() const noexcept
        {
            return runs_;
        }

        std::uint64_t OutputProgress::left_in_run(std::uint64_t offset,
                                                  std::uint64_t length) const noexcept
        {
            const std::uint64_t in_run = offset - runs_.run_start(run_at(runs_, offset));
            return runs_.run_length - in_run - length;
        }

        std::optional<OutputProgress::Position>
        OutputProgress::after(std::uint64_t offset, std::uint64_t length) const noexcept
        {
            Position at = offset == runs_.start ? Position{} : position_;
            if (at.run == runs_.run_count || offset != runs_.run_start(at.run) + at.in_run)
                return std::nullopt;
            at.in_run += length;
            if (at.in_run == runs_.run_length)
            {
                at.in_run = 0;
                ++at.run;
            }
            return at;
        }
    } // namespace Distributed
} // namespace SushiRuntime
