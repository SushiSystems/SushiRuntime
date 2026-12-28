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
    /** @brief The untimed submissions of the leader every race below starts with. */
    constexpr std::size_t K_LEAD = 4;

    /**
     * @brief Turns of a race on runs of one submission before its first timed one, with one other
     *        candidate.
     */
    constexpr std::size_t K_UNTIMED_OF_TWO = K_LEAD + 1;

    /**
     * @brief Turns of a race on runs of one submission before its first timed one, with two other
     *        candidates.
     */
    constexpr std::size_t K_UNTIMED_OF_THREE = K_LEAD + 2;

    static_assert(LaneRace::K_ROUNDS == 5 && LaneRace::K_DROP_ROUNDS == 2,
                  "The tests below state five rounds' times.");

    /**
     * @brief Plays @p race to its decision on runs of @p run submissions and returns its turns; a
     *        candidate's n-th timed turn takes entry n of @p submission_ns a submission.
     */
    std::vector<LaneRace::Turn> play(LaneRace& race,
                                     const std::vector<std::vector<std::uint64_t>>& submission_ns,
                                     std::size_t run)
    {
        std::vector<LaneRace::Turn> turns;
        std::vector<std::size_t> timed(submission_ns.size(), 0);
        std::size_t left = 0;
        while (!race.is_decided())
        {
            const bool starts_run = left == 0;
            left = starts_run ? run : left;
            const LaneRace::Turn turn = race.next(left, starts_run);
            const std::uint64_t each =
                turn.is_timed ? submission_ns[turn.candidate][timed[turn.candidate]++] : 0;
            race.advance(each * turn.submissions);
            left -= turn.submissions;
            turns.push_back(turn);
        }
        return turns;
    }

    /**
     * @brief Returns the five rounds' times of a candidate whose every submission takes @p each_ns.
     */
    std::vector<std::uint64_t> steady(std::uint64_t each_ns)
    {
        return std::vector<std::uint64_t>(LaneRace::K_ROUNDS, each_ns);
    }

    /** @brief Returns the candidates of @p count turns of @p turns from @p first on. */
    std::vector<std::size_t> candidates_of(const std::vector<LaneRace::Turn>& turns,
                                           std::size_t first, std::size_t count)
    {
        std::vector<std::size_t> candidates;
        for (std::size_t turn = first; turn < first + count; ++turn)
            candidates.push_back(turns[turn].candidate);
        return candidates;
    }

    /** @brief Returns @p candidates in rising order. */
    std::vector<std::size_t> sorted(std::vector<std::size_t> candidates)
    {
        std::sort(candidates.begin(), candidates.end());
        return candidates;
    }

    /**
     * @brief Moves @p race past the leader's lead and one submission of each of @p others
     *        candidates.
     */
    void run_untimed(LaneRace& race, std::size_t others)
    {
        for (std::size_t left = K_LEAD + others; left > 0; --left)
        {
            static_cast<void>(race.next(1, false));
            race.advance(0);
        }
    }
} // namespace

/**
 * @brief Tests that the leader leads alone, then each other candidate runs once in order, untimed.
 */
TEST(Small_LaneRace, TheLeaderLeadsThenTheOthersRunOnceInOrder)
{
    LaneRace race(3, 0, K_LEAD);

    const std::vector<LaneRace::Turn> turns =
        play(race, {steady(100), steady(100), steady(100)}, 1);

    EXPECT_EQ(candidates_of(turns, 0, K_UNTIMED_OF_THREE),
              (std::vector<std::size_t>{0, 0, 0, 0, 1, 2}));
    EXPECT_FALSE(turns[K_UNTIMED_OF_THREE - 1].is_timed);
    EXPECT_TRUE(turns[K_UNTIMED_OF_THREE].is_timed);
}

/** @brief Tests that every round times one burst of each candidate. */
TEST(Small_LaneRace, ARoundTimesOneBurstOfEachCandidate)
{
    LaneRace race(3, 0, K_LEAD);

    const std::vector<LaneRace::Turn> turns =
        play(race, {steady(100), steady(100), steady(100)}, 1);

    EXPECT_EQ(turns.size(), K_UNTIMED_OF_THREE + 3 * LaneRace::K_ROUNDS);
    EXPECT_EQ(sorted(candidates_of(turns, K_UNTIMED_OF_THREE, 3)),
              (std::vector<std::size_t>{0, 1, 2}));
    EXPECT_EQ(sorted(candidates_of(turns, turns.size() - 3, 3)),
              (std::vector<std::size_t>{0, 1, 2}));
}

/**
 * @brief Tests that the candidates change places between rounds, so none always follows the same
 *        one.
 */
TEST(Small_LaneRace, TheOrderOfTheCandidatesChangesBetweenRounds)
{
    LaneRace race(3, 0, K_LEAD);

    const std::vector<LaneRace::Turn> turns =
        play(race, {steady(100), steady(100), steady(100)}, 1);

    EXPECT_NE(candidates_of(turns, K_UNTIMED_OF_THREE, 3),
              candidates_of(turns, K_UNTIMED_OF_THREE + 3, 3));
}

/** @brief Tests that a long run is timed in bursts of K_BURST submissions. */
TEST(Small_LaneRace, ALongRunIsTimedInFullBursts)
{
    LaneRace race(2, 0, K_LEAD);
    run_untimed(race, 1);

    const LaneRace::Turn turn = race.next(100, false);

    EXPECT_TRUE(turn.is_timed);
    EXPECT_EQ(turn.submissions, LaneRace::K_BURST);
}

/** @brief Tests that runs shorter than a full burst are timed in bursts of their own length. */
TEST(Small_LaneRace, AShortRunIsTimedAsOneBurst)
{
    LaneRace race(2, 0, K_LEAD);
    run_untimed(race, 1);

    const LaneRace::Turn turn = race.next(3, true);

    EXPECT_TRUE(turn.is_timed);
    EXPECT_EQ(turn.submissions, 3u);
}

/** @brief Tests that what a run has left after its last whole burst runs untimed on the leader. */
TEST(Small_LaneRace, TheRestOfARunIsUntimedOnTheLeader)
{
    LaneRace race(2, 1, K_LEAD);
    run_untimed(race, 1);
    static_cast<void>(race.next(LaneRace::K_BURST + 2, true));
    race.advance(800);

    const LaneRace::Turn turn = race.next(2, false);

    EXPECT_FALSE(turn.is_timed);
    EXPECT_EQ(turn.candidate, 1u);
    EXPECT_EQ(turn.submissions, 2u);
}

/** @brief Tests that a run too short for the burst starts the rounds again with its own length. */
TEST(Small_LaneRace, AShorterRunStartsTheRoundsAgain)
{
    LaneRace race(2, 0, K_LEAD);
    run_untimed(race, 1);
    const std::size_t timed = race.next(LaneRace::K_BURST, true).candidate;
    race.advance(800);

    const LaneRace::Turn turn = race.next(2, true);

    EXPECT_TRUE(turn.is_timed);
    EXPECT_EQ(turn.submissions, 2u);
    EXPECT_EQ(race.median_ns(timed), LaneRace::K_UNTIMED);
}

/** @brief Tests that a turn never completed is given again. */
TEST(Small_LaneRace, ATurnNotMovedPastIsGivenAgain)
{
    LaneRace race(2, 0, K_LEAD);
    run_untimed(race, 1);
    const LaneRace::Turn cut = race.next(LaneRace::K_BURST, true);

    const LaneRace::Turn again = race.next(LaneRace::K_BURST, true);

    EXPECT_EQ(again.candidate, cut.candidate);
    EXPECT_TRUE(again.is_timed);
}

/**
 * @brief Tests that one very fast burst does not win a race the other candidate is faster in
 *        otherwise.
 */
TEST(Small_LaneRace, OneFastBurstDoesNotWin)
{
    LaneRace race(2, 0, K_LEAD);

    static_cast<void>(play(race, {steady(200), {140, 250, 250, 250, 250}}, 1));

    EXPECT_EQ(race.winner(), 0u);
    EXPECT_EQ(race.median_ns(1), 250u);
}

/** @brief Tests that the lowest median wins, though two slow bursts raise its candidate's mean. */
TEST(Small_LaneRace, TheLowestMedianWins)
{
    LaneRace race(2, 0, K_LEAD);

    static_cast<void>(play(race, {steady(200), {150, 290, 150, 290, 150}}, 1));

    EXPECT_EQ(race.winner(), 1u);
    EXPECT_EQ(race.median_ns(1), 150u);
}

/**
 * @brief Tests that the time of a burst is counted a submission, so bursts of any length compare.
 */
TEST(Small_LaneRace, AMedianIsTheTimeOfOneSubmission)
{
    LaneRace race(2, 0, K_LEAD);

    static_cast<void>(play(race, {steady(120), steady(100)}, LaneRace::K_BURST));

    EXPECT_EQ(race.burst(), LaneRace::K_BURST);
    EXPECT_EQ(race.median_ns(0), 120u);
    EXPECT_EQ(race.median_ns(1), 100u);
}

/** @brief Tests that two candidates whose medians tie leave the earlier one the winner. */
TEST(Small_LaneRace, ATieKeepsTheEarlierCandidate)
{
    LaneRace race(3, 0, K_LEAD);

    static_cast<void>(play(race, {steady(250), steady(200), steady(200)}, 1));

    EXPECT_EQ(race.winner(), 1u);
}

/**
 * @brief Tests that a candidate far behind the fastest in two rounds leaves, which decides a race
 *        of two.
 */
TEST(Small_LaneRace, ACandidateFarBehindTwiceLeavesTheRace)
{
    LaneRace race(2, 0, K_LEAD);

    const std::vector<LaneRace::Turn> turns = play(race, {steady(1000), steady(100)}, 1);

    EXPECT_EQ(turns.size(), K_UNTIMED_OF_TWO + 2 * LaneRace::K_DROP_ROUNDS);
    EXPECT_EQ(race.winner(), 1u);
}

/** @brief Tests that a candidate withdrawn before its first turn gets none and cannot win. */
TEST(Small_LaneRace, AWithdrawnCandidateGetsNoTurnAndCannotWin)
{
    LaneRace race(3, 0, K_LEAD);

    race.withdraw(1);
    const std::vector<LaneRace::Turn> turns = play(race, {steady(120), steady(1), steady(130)}, 1);

    EXPECT_EQ(turns.size(), K_UNTIMED_OF_TWO + 2 * LaneRace::K_ROUNDS);
    EXPECT_EQ(sorted(candidates_of(turns, K_UNTIMED_OF_TWO, 2)), (std::vector<std::size_t>{0, 2}));
    EXPECT_EQ(race.winner(), 0u);
}

/** @brief Tests that withdrawing all but one candidate decides the race for the one left. */
TEST(Small_LaneRace, TheLastCandidateLeftWinsAtOnce)
{
    LaneRace race(2, 0, K_LEAD);

    race.withdraw(1);

    EXPECT_TRUE(race.is_decided());
    EXPECT_EQ(race.winner(), 0u);
}

/** @brief Tests that a race of one candidate is decided before any turn. */
TEST(Small_LaneRace, ARaceOfOneIsDecidedAtOnce)
{
    const LaneRace race(1, 0, K_LEAD);

    EXPECT_TRUE(race.is_decided());
    EXPECT_EQ(race.winner(), 0u);
    EXPECT_EQ(race.median_ns(0), LaneRace::K_UNTIMED);
}
