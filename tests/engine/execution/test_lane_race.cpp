/**************************************************************************/
/* test_lane_race.cpp                                                     */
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
 * @file test_lane_race.cpp
 * @brief Tests LaneRace, which orders a race of a plan's recordings and picks the fastest.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/lane_race.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    static_assert(LaneRace::K_TIMED_ROUNDS >= 2, "A test below times each candidate in two rounds.");

    /**
     * @brief Returns the turns of @p race up to its decision; a candidate's n-th timed turn takes
     *        @p elapsed_ns of it at n, or its last entry past the end.
     */
    std::vector<LaneRace::Turn> run_out(LaneRace& race, const std::vector<std::vector<std::uint64_t>>& elapsed_ns)
    {
        std::vector<LaneRace::Turn> turns;
        std::vector<std::size_t> timed(elapsed_ns.size(), 0);
        while (!race.is_decided())
        {
            const LaneRace::Turn turn = race.next();
            turns.push_back(turn);
            std::uint64_t elapsed = 0;
            if (turn.is_timed)
            {
                const std::vector<std::uint64_t>& times = elapsed_ns[turn.candidate];
                elapsed = times[std::min(timed[turn.candidate]++, times.size() - 1)];
            }
            race.advance(elapsed);
        }
        return turns;
    }

    /** @brief Returns the candidate of each turn in @p turns. */
    std::vector<std::size_t> candidates_of(const std::vector<LaneRace::Turn>& turns)
    {
        std::vector<std::size_t> candidates;
        for (const LaneRace::Turn& turn : turns)
            candidates.push_back(turn.candidate);
        return candidates;
    }

    /** @brief Moves @p race past the first candidate's lead turns. */
    void run_lead(LaneRace& race)
    {
        for (std::size_t turn = 0; turn < LaneRace::K_LEAD_TURNS; ++turn)
            race.advance(0);
    }

    /** @brief Returns whether any turn in @p turns is timed. */
    bool any_timed(const std::vector<LaneRace::Turn>& turns)
    {
        return std::any_of(turns.begin(), turns.end(), [](const LaneRace::Turn& turn) { return turn.is_timed; });
    }
} // namespace

/** @brief Tests that the first candidate leads alone, then each other one warms once in order, untimed. */
TEST(Small_LaneRace, TheFirstCandidateLeadsThenTheOthersWarmInOrder)
{
    LaneRace race(3);
    std::vector<std::size_t> expected(LaneRace::K_LEAD_TURNS, 0);
    expected.push_back(1);
    expected.push_back(2);

    const std::vector<LaneRace::Turn> turns = run_out(race, {{100}, {100}, {100}});
    const auto untimed_end = turns.begin() + static_cast<std::ptrdiff_t>(LaneRace::K_LEAD_TURNS + 2);
    const std::vector<LaneRace::Turn> untimed(turns.begin(), untimed_end);

    EXPECT_EQ(candidates_of(untimed), expected);
    EXPECT_FALSE(any_timed(untimed));
}

/** @brief Tests that a round times one turn of each candidate, in candidate order. */
TEST(Small_LaneRace, ARoundTimesOneTurnOfEachCandidateInOrder)
{
    LaneRace race(2);

    const std::vector<LaneRace::Turn> turns = run_out(race, {{100}, {100}});
    const auto first_timed = turns.begin() + static_cast<std::ptrdiff_t>(LaneRace::K_LEAD_TURNS + 1);
    const std::vector<LaneRace::Turn> round(first_timed, first_timed + 2);

    EXPECT_EQ(candidates_of(round), (std::vector<std::size_t>{0, 1}));
    EXPECT_TRUE(round[0].is_timed && round[1].is_timed);
}

/** @brief Tests that a race of three takes the lead, two warm turns and K_TIMED_ROUNDS timed turns of each. */
TEST(Small_LaneRace, ARaceTakesTheLeadTheWarmTurnsAndEveryRound)
{
    LaneRace race(3);

    const std::vector<LaneRace::Turn> turns = run_out(race, {{100}, {100}, {100}});

    EXPECT_EQ(turns.size(), LaneRace::K_LEAD_TURNS + 2 + 3 * LaneRace::K_TIMED_ROUNDS);
}

/** @brief Tests that the candidate whose fastest timed turn is fastest wins, whichever round it came in. */
TEST(Small_LaneRace, TheFastestTimedTurnWins)
{
    LaneRace race(3);

    static_cast<void>(run_out(race, {{400, 300}, {500, 200}, {250, 260}}));

    EXPECT_EQ(race.winner(), 1u);
    EXPECT_EQ(race.best_ns(0), 300u);
    EXPECT_EQ(race.best_ns(1), 200u);
}

/** @brief Tests that two candidates whose fastest timed turns tie leave the earlier one the winner. */
TEST(Small_LaneRace, ATieKeepsTheEarlierCandidate)
{
    LaneRace race(3);

    static_cast<void>(run_out(race, {{300}, {200, 400}, {200}}));

    EXPECT_EQ(race.winner(), 1u);
}

/** @brief Tests that a candidate withdrawn at its warm turn gets no further turn and cannot win. */
TEST(Small_LaneRace, AWithdrawnCandidateGetsNoTurnAndCannotWin)
{
    LaneRace race(3);
    run_lead(race);

    race.withdraw(1);
    const std::vector<LaneRace::Turn> turns = run_out(race, {{300}, {1}, {400}});
    const std::vector<std::size_t> candidates = candidates_of(turns);

    EXPECT_EQ(std::count(candidates.begin(), candidates.end(), std::size_t{1}), 0);
    EXPECT_EQ(turns.size(), 1 + 2 * LaneRace::K_TIMED_ROUNDS);
    EXPECT_EQ(race.winner(), 0u);
}

/** @brief Tests that withdrawing all but one candidate decides the race for the one left. */
TEST(Small_LaneRace, TheLastCandidateLeftWinsAtOnce)
{
    LaneRace race(2);

    race.withdraw(1);

    EXPECT_TRUE(race.is_decided());
    EXPECT_EQ(race.winner(), 0u);
}

/** @brief Tests that a race of one candidate is decided before any turn. */
TEST(Small_LaneRace, ARaceOfOneIsDecidedAtOnce)
{
    const LaneRace race(1);

    EXPECT_TRUE(race.is_decided());
    EXPECT_EQ(race.winner(), 0u);
    EXPECT_EQ(race.best_ns(0), LaneRace::K_UNTIMED);
}
