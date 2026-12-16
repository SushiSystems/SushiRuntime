/**************************************************************************/
/* lane_race.hpp                                                          */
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
 * @file lane_race.hpp
 * @brief Declares LaneRace, which orders a race of a plan's recordings and picks the fastest.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Orders the submissions that race several recordings of one plan, and picks the
         *        one whose fastest timed submission was fastest; a tie keeps the earlier one.
         *
         * K_LEAD_TURNS of the first, one of each other, then K_TIMED_ROUNDS rounds timing one of each.
         * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
         */
        class SUSHIRUNTIME_API LaneRace final
        {
            public:
                /** @brief Untimed submissions of the first candidate before any other is recorded. */
                static constexpr std::size_t K_LEAD_TURNS = 8;

                /** @brief Rounds that time one submission of each candidate. */
                static constexpr std::size_t K_TIMED_ROUNDS = 4;

                /** @brief Stands for a candidate that ran no timed submission. */
                static constexpr std::uint64_t K_UNTIMED = std::numeric_limits<std::uint64_t>::max();

                /** @brief Names the candidate of one submission and whether it is timed. */
                struct Turn
                {
                    std::size_t candidate = 0; /**< The candidate the submission runs. */
                    bool is_timed = false;     /**< Whether the submission is timed alone. */
                };

                /**
                 * @brief Starts a race of @p candidates candidates; one candidate is decided at once.
                 * @pre @p candidates is at least one.
                 */
                explicit LaneRace(std::size_t candidates);

                /** @brief Returns whether the race is over, so winner() names the choice. */
                [[nodiscard]] bool is_decided() const noexcept
                {
                    return next_ == turns_.size();
                }

                /**
                 * @brief Returns the turn of the next submission.
                 * @pre is_decided() is false.
                 */
                [[nodiscard]] Turn next() const noexcept;

                /**
                 * @brief Moves past the turn next() returned; @p elapsed_ns is the time of its
                 *        submission, and is ignored when the turn is not timed.
                 * @pre is_decided() is false.
                 */
                void advance(std::uint64_t elapsed_ns) noexcept;

                /**
                 * @brief Takes @p candidate out of the race, as when it cannot be recorded; the
                 *        race is decided once one candidate is left.
                 * @pre Another candidate stays in the race.
                 */
                void withdraw(std::size_t candidate) noexcept;

                /**
                 * @brief Returns the candidate whose fastest timed submission is fastest; the first
                 *        one in the race when none was timed.
                 * @pre is_decided() is true.
                 */
                [[nodiscard]] std::size_t winner() const noexcept;

                /** @brief Returns @p candidate's fastest timed submission in nanoseconds, or K_UNTIMED. */
                [[nodiscard]] std::uint64_t best_ns(std::size_t candidate) const noexcept
                {
                    return best_ns_[candidate];
                }

            private:
                /** @brief Moves past the turns of withdrawn candidates, and to the end when one is left. */
                void skip_withdrawn() noexcept;

                std::vector<Turn> turns_;            /**< Every turn of the race, in order. */
                std::size_t next_ = 0;               /**< The index of the next turn. */
                std::vector<std::uint64_t> best_ns_; /**< Each candidate's fastest timed submission, or K_UNTIMED. */
                std::vector<bool> withdrawn_;        /**< Whether each candidate left the race. */
                std::size_t running_ = 0;            /**< Candidates still in the race. */
        };

    } // namespace Execution
} // namespace SushiRuntime
