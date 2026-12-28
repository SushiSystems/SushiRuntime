/**************************************************************************/
/* drift_watch.hpp                                                        */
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
 * @file drift_watch.hpp
 * @brief Declares DriftWatch, which says when a race's winner has changed speed since it won.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Compares the time a race's winner takes now with the time it won with, and says
         *        when to time it next.
         *
         * A race run again that keeps its winner doubles the submissions between two samples.
         * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
         */
        class SUSHIRUNTIME_API DriftWatch final
        {
            public:
                /** @brief Submissions between two samples after a race that chose a new winner. */
                static constexpr std::size_t K_FIRST_INTERVAL = 1024;

                /** @brief Submissions between two samples at most. */
                static constexpr std::size_t K_LONGEST_INTERVAL = std::size_t{1} << 20;

                /** @brief Samples whose median is compared with the winning time. */
                static constexpr std::size_t K_SAMPLES = 5;

                /**
                 * @brief How many times slower or faster than it won the winner runs before it has
                 *        drifted.
                 */
                static constexpr double K_DRIFT_RATIO = 1.25;

                /**
                 * @brief Starts watching a winner.
                 * @param winning_ns The time a submission it won with.
                 * @param is_same_winner Whether the race before this one chose the same candidate.
                 */
                void begin(std::uint64_t winning_ns, bool is_same_winner);

                /** @brief Returns the submissions to make before the next sample. */
                [[nodiscard]] std::size_t interval() const noexcept
                {
                    return interval_;
                }

                /**
                 * @brief Takes one sample and returns whether the winner has drifted: whether the
                 *        median of the last K_SAMPLES samples left the winning time by
                 *        K_DRIFT_RATIO.
                 * @param submission_ns The time a submission took, timed as the race timed it.
                 */
                [[nodiscard]] bool has_drifted_at(std::uint64_t submission_ns);

            private:
                /** @brief The time a submission the winner won with. */
                std::uint64_t winning_ns_ = 0;
                /** @brief Submissions between two samples. */
                std::size_t interval_ = K_FIRST_INTERVAL;
                std::vector<std::uint64_t> samples_; /**< Samples since the last comparison. */
        };

    } // namespace Internal::Execution
} // namespace SushiRuntime
