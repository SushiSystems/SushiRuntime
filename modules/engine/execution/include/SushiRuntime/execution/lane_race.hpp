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
#include <random>
#include <vector>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Orders the submissions that race several recordings of one plan and picks the one
         *        whose median time a submission is lowest; a tie keeps the earlier one.
         *
         * The leader's lead comes first, then one submission of each other candidate, then rounds
         * that time one burst of every candidate, back to back, in an order drawn anew each round.
         * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
         */
        class SUSHIRUNTIME_API LaneRace final
        {
            public:
                /**
                 * @brief Submissions of one timed burst in a run that makes as many before it
                 *        waits.
                 */
                static constexpr std::size_t K_BURST = 8;

                /** @brief Rounds that time one burst of each candidate. */
                static constexpr std::size_t K_ROUNDS = 5;

                /** @brief How many times a round's fastest burst a candidate's burst may take. */
                static constexpr double K_DROP_RATIO = 1.5;

                /** @brief Rounds past K_DROP_RATIO after which a candidate leaves the race. */
                static constexpr std::size_t K_DROP_ROUNDS = 2;

                /** @brief Stands for a candidate no burst was timed of. */
                static constexpr std::uint64_t K_UNTIMED = std::numeric_limits<std::uint64_t>::max();

                /**
                 * @brief Names the candidate of the next submissions, how many they are and whether
                 *        they are timed.
                 */
                struct Turn
                {
                    std::size_t candidate = 0;   /**< The candidate the submissions run. */
                    std::size_t submissions = 1; /**< Submissions of the turn, at least one. */
                    /** @brief Whether the turn is timed alone, from a drained queue to one. */
                    bool is_timed = false;
                };

                /**
                 * @brief Starts a race of @p candidates candidates; one candidate is decided at once.
                 * @param leader The candidate the lead and the submissions no burst fits run on.
                 * @param lead Untimed submissions of the leader before any other candidate runs.
                 * @pre @p leader is below @p candidates.
                 */
                LaneRace(std::size_t candidates, std::size_t leader, std::size_t lead);

                /** @brief Returns whether the race is over, so winner() names the choice. */
                [[nodiscard]] bool is_decided() const noexcept
                {
                    return is_decided_;
                }

                /**
                 * @brief Returns the next turn. The first run to offer a burst sets its length, at
                 *        most K_BURST; a run too short for it starts the rounds again with its own.
                 * @param before_drain Submissions the run makes before it waits, this one counted.
                 * @param starts_run Whether the next submission is a run's first.
                 * @pre is_decided() is false and @p before_drain is one or more.
                 */
                [[nodiscard]] Turn next(std::size_t before_drain, bool starts_run);

                /**
                 * @brief Moves past the turn next() returned last; a turn that was not completed is
                 *        not moved past, and next() gives another.
                 * @param elapsed_ns The time of the turn, ignored when it is not timed.
                 */
                void advance(std::uint64_t elapsed_ns);

                /**
                 * @brief Takes @p candidate out of the race, as when it cannot be recorded; the
                 *        race is decided once one candidate is left.
                 * @pre @p candidate is not the leader and ran no turn yet.
                 */
                void withdraw(std::size_t candidate);

                /**
                 * @brief Returns the candidate whose median time a submission is lowest; the one
                 *        left when the others were withdrawn.
                 * @pre is_decided() is true.
                 */
                [[nodiscard]] std::size_t winner() const;

                /**
                 * @brief Returns @p candidate's median time a submission in nanoseconds, or
                 *        K_UNTIMED.
                 */
                [[nodiscard]] std::uint64_t median_ns(std::size_t candidate) const;

                /**
                 * @brief Returns the submissions of one timed burst, or zero before a run set them.
                 */
                [[nodiscard]] std::size_t burst() const noexcept
                {
                    return burst_;
                }

            private:
                /**
                 * @brief Draws the order of the next round over the candidates still in the race.
                 */
                void draw_round();

                /**
                 * @brief Forgets every timed burst and starts the rounds with bursts of @p
                 *        submissions.
                 */
                void start_rounds(std::size_t submissions);

                /**
                 * @brief Takes out the candidates a round left far behind, and decides after the
                 *        last round.
                 */
                void finish_round();

                std::size_t leader_; /**< The candidate of the untimed submissions. */
                std::size_t lead_left_;                        /**< Submissions left of the lead. */
                /** @brief Candidates that ran no turn yet, in order. */
                std::vector<std::size_t> unrun_;
                /** @brief The candidates of the round, in its order. */
                std::vector<std::size_t> round_;
                std::size_t round_next_ = 0; /**< The index in round_ of the next burst. */
                std::size_t rounds_done_ = 0; /**< Rounds completed at this burst length. */
                std::size_t burst_ = 0; /**< Submissions of a timed burst, or zero. */
                /** @brief Each candidate's time a submission, by round. */
                std::vector<std::vector<std::uint64_t>> times_;
                /** @brief Rounds each candidate was past K_DROP_RATIO. */
                std::vector<std::size_t> far_behind_;
                std::vector<bool> is_out_; /**< Whether each candidate left the race. */
                std::size_t running_;                          /**< Candidates still in the race. */
                bool is_decided_ = false;                      /**< Whether the race is over. */
                Turn turn_; /**< The turn next() returned last. */
                std::minstd_rand random_; /**< Draws each round's order from a fixed seed. */
        };

    } // namespace Execution
} // namespace SushiRuntime
