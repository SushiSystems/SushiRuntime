/**************************************************************************/
/* test_raced_steps.cpp                                                   */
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
 * @file test_raced_steps.cpp
 * @brief Tests RacedSteps, which races a plan's candidate recordings on the plan's own steps.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/execution/drift_watch.hpp>
#include <SushiRuntime/execution/lane_race.hpp>
#include <SushiRuntime/execution/raced_steps.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Runs of one submission a race of three candidates takes before it is decided. */
    constexpr std::size_t K_RACE_OF_THREE = RacedSteps::K_LEAD + 2 + 3 * LaneRace::K_ROUNDS;

    /** @brief Runs of one submission a race of two candidates takes before it is decided. */
    constexpr std::size_t K_RACE_OF_TWO = RacedSteps::K_LEAD + 1 + 2 * LaneRace::K_ROUNDS;

    /**
     * @brief Submissions a winner makes before DriftWatch has the samples to compare, a race of
     *        three past them included.
     */
    constexpr std::size_t K_DRIFT_AND_RACE =
        DriftWatch::K_SAMPLES * (DriftWatch::K_FIRST_INTERVAL + 1) + K_RACE_OF_THREE;

    /** @brief Stands for no candidate in a RaceSetup field. */
    constexpr std::size_t K_NONE = 3;

    /** @brief Holds what the fake recordings of one race did. */
    struct RaceLog
    {
        std::vector<std::size_t> submitted;            /**< The candidate of each submission, in order. */
        std::vector<std::size_t> recorded;             /**< The candidate of each call to the recorder, in order. */
        std::vector<bool> freed{false, false, false};  /**< Whether each candidate's recording was freed. */
        std::vector<int> refreshed{0, 0, 0};           /**< How often each candidate's recording was refreshed. */
        /** @brief The time of one submission of each candidate. */
        std::vector<std::uint64_t> submission_ns{130, 100, 120};
    };

    /** @brief Names how the three fake recordings of a race behave. */
    struct RaceSetup
    {
        std::size_t fails = K_NONE;  /**< The candidate whose recording the device refuses. */
        std::size_t breaks = K_NONE; /**< The candidate whose recording a task body's error ends. */
        std::size_t stale = K_NONE;  /**< The candidate recorded as not current. */
        std::size_t fixed = K_NONE;  /**< The candidate whose recording offers no refresh. */
    };

    /**
     * @brief Stands for a recording whose every submission moves a manual clock by the time the log
     *        states.
     */
    class TimedSteps final : public RecordedSteps, public RefreshableSteps
    {
        public:
            /** @brief Makes candidate @p candidate's recording. */
            TimedSteps(std::size_t candidate, ManualClock& clock, RaceLog& log,
                       const RaceSetup& setup)
                : candidate_(candidate),
                  clock_(clock),
                  log_(log),
                  current_(candidate != setup.stale),
                  refreshes_(candidate != setup.fixed)
            {

            }

            /** @brief Notes that the recording was freed. */
            ~TimedSteps() override
            {
                log_.freed[candidate_] = true;
            }

            /** @brief Returns one step a submission. */
            [[nodiscard]] std::size_t steps() const noexcept override
            {
                return 1;
            }

            /** @brief Notes the submission and moves the clock by its time. */
            void submit(sycl::queue& /*queue*/, std::size_t /*before_drain*/) override
            {
                log_.submitted.push_back(candidate_);
                clock_.advance(log_.submission_ns[candidate_]);
            }

            /** @brief Returns whether the setup made the recording current. */
            [[nodiscard]] bool is_current() override
            {
                return current_;
            }

            /** @brief Returns this recording, or null when the setup made it offer no refresh. */
            [[nodiscard]] RefreshableSteps* refreshable() noexcept override
            {
                return refreshes_ ? this : nullptr;
            }

            /**
             * @brief Reports as many lanes as the candidate's number, to tell the recordings apart.
             */
            [[nodiscard]] ReplayStatistics statistics() const override
            {
                ReplayStatistics recorded;
                recorded.lanes = static_cast<std::uint32_t>(candidate_);
                return recorded;
            }

            /** @brief Notes the refresh and says it held. */
            [[nodiscard]] bool refresh() override
            {
                ++log_.refreshed[candidate_];
                return true;
            }

        private:
            std::size_t candidate_; /**< The candidate the recording stands for. */
            ManualClock& clock_;    /**< Moves by each submission's time. */
            RaceLog& log_; /**< States the submission times and notes what the recording did. */
            bool current_;          /**< What is_current() returns. */
            bool refreshes_;        /**< Whether refreshable() offers this recording. */
    };

    /** @brief Sets up a race of three candidates whose submissions take 130, 100 and 120 ns. */
    class RaceOfThree
    {
        public:
            /** @brief Races the three candidates as @p setup says they behave. */
            explicit RaceOfThree(RaceSetup setup = {}) : setup_(setup)
            {
                RacedSteps::Recorder record = [this](std::size_t candidate) -> RacedSteps::Recording
                {
                    log_.recorded.push_back(candidate);
                    if (candidate == setup_.fails)
                        throw sycl::exception(sycl::make_error_code(sycl::errc::feature_not_supported), "refused");
                    if (candidate == setup_.breaks)
                        throw std::runtime_error("a task body failed");
                    return make(candidate);
                };
                steps_ = std::make_unique<RacedSteps>(make(0), std::vector<const char*>{"a", "b", "c"},
                                                      std::move(record), clock_);
            }

            /** @brief Submits @p count runs of one submission. */
            void submit(std::size_t count)
            {
                for (std::size_t run = 0; run < count; ++run)
                    steps_->submit(queue_, 1);
            }

            /** @brief Submits the first @p submissions submissions of one run of @p length. */
            void run(std::size_t length, std::size_t submissions)
            {
                for (std::size_t submission = 0; submission < submissions; ++submission)
                    steps_->submit(queue_, length - submission);
            }

            /** @brief Makes every later submission of @p candidate take @p submission_ns. */
            void retime(std::size_t candidate, std::uint64_t submission_ns)
            {
                log_.submission_ns[candidate] = submission_ns;
            }

            /** @brief Returns the race. */
            [[nodiscard]] RacedSteps& steps() noexcept
            {
                return *steps_;
            }

            /** @brief Returns what the race's recordings did. */
            [[nodiscard]] const RaceLog& log() const noexcept
            {
                return log_;
            }

            /** @brief Returns the candidates of the last @p count submissions. */
            [[nodiscard]] std::vector<std::size_t> last_submitted(std::size_t count) const
            {
                return {log_.submitted.end() - static_cast<std::ptrdiff_t>(count), log_.submitted.end()};
            }

        private:
            /** @brief Returns @p candidate's recording. */
            RacedSteps::Recording make(std::size_t candidate)
            {
                return std::make_unique<TimedSteps>(candidate, clock_, log_, setup_);
            }

            RaceSetup setup_;                   /**< How the recordings behave. */
            ManualClock clock_;                 /**< The race's clock. */
            RaceLog log_;                       /**< What the recordings did. */
            sycl::queue queue_;                 /**< The queue the race waits on; nothing runs on it. */
            std::unique_ptr<RacedSteps> steps_; /**< The race under test. */
    };
} // namespace

/** @brief Tests that every submission after the race runs the candidate whose submissions were fastest. */
TEST(Medium_RacedSteps, EverySubmissionAfterTheRaceRunsTheFastestCandidate)
{
    RaceOfThree race;

    race.submit(K_RACE_OF_THREE + 5);

    EXPECT_EQ(race.last_submitted(5), std::vector<std::size_t>(5, 1));
}

/** @brief Tests that the race frees every recording but the winner's once it is decided. */
TEST(Medium_RacedSteps, TheLosersAreFreedOnceTheRaceIsDecided)
{
    RaceOfThree race;

    race.submit(K_RACE_OF_THREE);

    EXPECT_EQ(race.log().freed, (std::vector<bool>{true, false, true}));
}

/** @brief Tests that the first candidate's lead records no other candidate. */
TEST(Medium_RacedSteps, TheLeadRecordsNoOtherCandidate)
{
    RaceOfThree race;

    race.submit(RacedSteps::K_LEAD);

    EXPECT_TRUE(race.log().recorded.empty());
}

/** @brief Tests that a candidate is recorded at its first turn, the one after the lead. */
TEST(Medium_RacedSteps, ACandidateIsRecordedAtItsFirstTurn)
{
    RaceOfThree race;

    race.submit(RacedSteps::K_LEAD + 1);

    EXPECT_EQ(race.log().recorded, std::vector<std::size_t>{1});
}

/** @brief Tests that a candidate whose recording throws leaves the race and its turn runs the next candidate. */
TEST(Medium_RacedSteps, ACandidateWhoseRecordingThrowsLeavesTheRace)
{
    RaceSetup setup;
    setup.fails = 1;
    RaceOfThree race(setup);

    race.submit(K_RACE_OF_TWO + 1);

    EXPECT_EQ(race.log().submitted[RacedSteps::K_LEAD], 2u);
    EXPECT_EQ(race.last_submitted(1), std::vector<std::size_t>{2});
}

/** @brief Tests that a candidate a task body fails in leaves the race as a refused one does. */
TEST(Medium_RacedSteps, ACandidateWhoseTaskBodyThrowsLeavesTheRace)
{
    RaceSetup setup;
    setup.breaks = 1;
    RaceOfThree race(setup);

    race.submit(K_RACE_OF_TWO + 1);

    EXPECT_EQ(race.log().submitted[RacedSteps::K_LEAD], 2u);
    EXPECT_EQ(race.last_submitted(1), std::vector<std::size_t>{2});
}

/** @brief Tests that a race whose recorded candidate is not current is not current. */
TEST(Medium_RacedSteps, ARaceIsNotCurrentWhenARecordedCandidateIsNot)
{
    RaceSetup setup;
    setup.stale = 1;
    RaceOfThree race(setup);

    race.submit(RacedSteps::K_LEAD + 1);

    EXPECT_FALSE(race.steps().is_current());
}

/** @brief Tests that a refresh mid-race refreshes the recordings that are not current, and only them. */
TEST(Medium_RacedSteps, AMidRaceRefreshRefreshesTheStaleRecordings)
{
    RaceSetup setup;
    setup.stale = 1;
    RaceOfThree race(setup);
    race.submit(RacedSteps::K_LEAD + 1);

    const bool refreshed = race.steps().refreshable()->refresh();

    EXPECT_TRUE(refreshed);
    EXPECT_EQ(race.log().refreshed, (std::vector<int>{0, 1, 0}));
}

/** @brief Tests that a refresh mid-race fails, refreshing nothing, when a stale recording offers no refresh. */
TEST(Medium_RacedSteps, AMidRaceRefreshFailsWhenAStaleRecordingOffersNone)
{
    RaceSetup setup;
    setup.stale = 1;
    setup.fixed = 1;
    RaceOfThree race(setup);
    race.submit(RacedSteps::K_LEAD + 1);

    const bool refreshed = race.steps().refreshable()->refresh();

    EXPECT_FALSE(refreshed);
    EXPECT_EQ(race.log().refreshed, (std::vector<int>{0, 0, 0}));
}

/**
 * @brief Tests that a run longer than the race's burst times its submissions back to back, one
 *        candidate a burst.
 */
TEST(Medium_RacedSteps, ALongRunTimesFullBurstsOfOneCandidate)
{
    RaceOfThree race;
    const std::size_t untimed = RacedSteps::K_LEAD + 2;

    race.run(100, untimed + LaneRace::K_BURST);

    const std::vector<std::size_t> burst = race.last_submitted(LaneRace::K_BURST);
    EXPECT_EQ(burst, std::vector<std::size_t>(LaneRace::K_BURST, burst.front()));
}

/** @brief Tests that a burst a run ended inside is run whole again by the next run. */
TEST(Medium_RacedSteps, ABurstCutByTheEndOfARunIsRunAgain)
{
    RaceOfThree race;
    race.run(100, RacedSteps::K_LEAD + 2 + 3);
    const std::size_t cut = race.last_submitted(1).front();

    race.run(200, LaneRace::K_BURST);

    EXPECT_EQ(race.last_submitted(LaneRace::K_BURST),
              std::vector<std::size_t>(LaneRace::K_BURST, cut));
}

/** @brief Tests that a winner that becomes slower than the others is raced again and loses. */
TEST(Medium_RacedSteps, AWinnerThatSlowsDownIsRacedAgain)
{
    RaceOfThree race;
    race.submit(K_RACE_OF_THREE);

    race.retime(1, 140);
    race.submit(K_DRIFT_AND_RACE);

    EXPECT_EQ(race.last_submitted(1), std::vector<std::size_t>{2});
}

/**
 * @brief Tests that a race of short runs is run again, once, when a run is long enough for full
 *        bursts.
 */
TEST(Medium_RacedSteps, ALongerRunRacesTheCandidatesAgain)
{
    RaceOfThree race;
    race.submit(K_RACE_OF_THREE);

    race.run(1000, 1000);
    race.run(1000, 1000);

    EXPECT_EQ(race.log().recorded, (std::vector<std::size_t>{1, 2, 0, 2}));
}

/**
 * @brief Tests that a decided race reports its winner's recording and the step time it won with.
 */
TEST(Medium_RacedSteps, ADecidedRaceReportsTheWinnersStepTime)
{
    RaceOfThree race;
    race.submit(K_RACE_OF_THREE);

    const ReplayStatistics reported = race.steps().statistics();

    EXPECT_EQ(reported.lanes, 1u);
    EXPECT_DOUBLE_EQ(reported.measured_step_us, 0.1);
}

/** @brief Tests that a race not decided yet reports its first recording and no measured time. */
TEST(Medium_RacedSteps, AnUndecidedRaceReportsNoStepTime)
{
    RaceOfThree race;
    race.submit(RacedSteps::K_LEAD + 1);

    const ReplayStatistics reported = race.steps().statistics();

    EXPECT_EQ(reported.lanes, 0u);
    EXPECT_DOUBLE_EQ(reported.measured_step_us, 0.0);
}

/**
 * @brief Tests that a refresh after the race refreshes the winner's recording when it is not
 *        current.
 */
TEST(Medium_RacedSteps, ADecidedRaceRefreshesItsStaleWinner)
{
    RaceSetup setup;
    setup.stale = 1;
    RaceOfThree race(setup);
    race.submit(K_RACE_OF_THREE);

    const bool refreshed = race.steps().refreshable()->refresh();

    EXPECT_TRUE(refreshed);
    EXPECT_EQ(race.log().refreshed, (std::vector<int>{0, 1, 0}));
}
