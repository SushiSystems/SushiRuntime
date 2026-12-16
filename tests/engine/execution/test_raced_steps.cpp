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
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/execution/lane_race.hpp>
#include <SushiRuntime/execution/raced_steps.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Submissions a race of three candidates takes before it is decided. */
    constexpr std::size_t K_RACE_OF_THREE = LaneRace::K_LEAD_TURNS + 2 + 3 * LaneRace::K_TIMED_ROUNDS;

    /** @brief Submissions a race of two candidates takes before it is decided. */
    constexpr std::size_t K_RACE_OF_TWO = LaneRace::K_LEAD_TURNS + 1 + 2 * LaneRace::K_TIMED_ROUNDS;

    /** @brief Stands for no candidate in a RaceSetup field. */
    constexpr std::size_t K_NONE = 3;

    /** @brief Holds what the fake recordings of one race did. */
    struct RaceLog
    {
        std::vector<std::size_t> submitted;            /**< The candidate of each submission, in order. */
        std::vector<std::size_t> recorded;             /**< The candidate of each call to the recorder, in order. */
        std::vector<bool> freed{false, false, false};  /**< Whether each candidate's recording was freed. */
        std::vector<int> refreshed{0, 0, 0};           /**< How often each candidate's recording was refreshed. */
    };

    /** @brief Names how the three fake recordings of a race behave. */
    struct RaceSetup
    {
        std::size_t fails = K_NONE;  /**< The candidate whose recording throws. */
        std::size_t stale = K_NONE;  /**< The candidate recorded as not current. */
        std::size_t fixed = K_NONE;  /**< The candidate whose recording offers no refresh. */
    };

    /** @brief Stands for a recording whose every submission takes a fixed time on a manual clock. */
    class TimedSteps final : public RecordedSteps, public RefreshableSteps
    {
        public:
            /** @brief Makes candidate @p candidate's recording, whose submissions take @p submit_ns each. */
            TimedSteps(std::size_t candidate, std::uint64_t submit_ns, ManualClock& clock, RaceLog& log,
                       const RaceSetup& setup)
                : candidate_(candidate),
                  submit_ns_(submit_ns),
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
            void submit(sycl::queue& /*queue*/) override
            {
                log_.submitted.push_back(candidate_);
                clock_.advance(submit_ns_);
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

            /** @brief Notes the refresh and says it held. */
            [[nodiscard]] bool refresh() override
            {
                ++log_.refreshed[candidate_];
                return true;
            }

        private:
            std::size_t candidate_;   /**< The candidate the recording stands for. */
            std::uint64_t submit_ns_; /**< The time of one submission. */
            ManualClock& clock_;      /**< Moves by each submission's time. */
            RaceLog& log_;            /**< Notes the submissions, refreshes and the free. */
            bool current_;            /**< What is_current() returns. */
            bool refreshes_;          /**< Whether refreshable() offers this recording. */
    };

    /** @brief Sets up a race of three candidates whose submissions take 300, 100 and 200 ns. */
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
                    return make(candidate);
                };
                steps_ = std::make_unique<RacedSteps>(make(0), std::vector<const char*>{"a", "b", "c"},
                                                      std::move(record), clock_);
            }

            /** @brief Submits @p count steps of the race to the test's queue. */
            void submit(std::size_t count)
            {
                for (std::size_t step = 0; step < count; ++step)
                    steps_->submit(queue_);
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
                return std::make_unique<TimedSteps>(candidate, K_SUBMIT_NS[candidate], clock_, log_, setup_);
            }

            /** @brief Each candidate's time a submission. */
            static constexpr std::uint64_t K_SUBMIT_NS[] = {300, 100, 200};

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

    race.submit(LaneRace::K_LEAD_TURNS);

    EXPECT_TRUE(race.log().recorded.empty());
}

/** @brief Tests that a candidate is recorded at its first turn, the one after the lead. */
TEST(Medium_RacedSteps, ACandidateIsRecordedAtItsFirstTurn)
{
    RaceOfThree race;

    race.submit(LaneRace::K_LEAD_TURNS + 1);

    EXPECT_EQ(race.log().recorded, std::vector<std::size_t>{1});
}

/** @brief Tests that a candidate whose recording throws leaves the race and its turn runs the next candidate. */
TEST(Medium_RacedSteps, ACandidateWhoseRecordingThrowsLeavesTheRace)
{
    RaceSetup setup;
    setup.fails = 1;
    RaceOfThree race(setup);

    race.submit(K_RACE_OF_TWO + 1);

    EXPECT_EQ(race.log().submitted[LaneRace::K_LEAD_TURNS], 2u);
    EXPECT_EQ(race.last_submitted(1), std::vector<std::size_t>{2});
}

/** @brief Tests that a race whose recorded candidate is not current is not current. */
TEST(Medium_RacedSteps, ARaceIsNotCurrentWhenARecordedCandidateIsNot)
{
    RaceSetup setup;
    setup.stale = 1;
    RaceOfThree race(setup);

    race.submit(LaneRace::K_LEAD_TURNS + 1);

    EXPECT_FALSE(race.steps().is_current());
}

/** @brief Tests that a refresh mid-race refreshes the recordings that are not current, and only them. */
TEST(Medium_RacedSteps, AMidRaceRefreshRefreshesTheStaleRecordings)
{
    RaceSetup setup;
    setup.stale = 1;
    RaceOfThree race(setup);
    race.submit(LaneRace::K_LEAD_TURNS + 1);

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
    race.submit(LaneRace::K_LEAD_TURNS + 1);

    const bool refreshed = race.steps().refreshable()->refresh();

    EXPECT_FALSE(refreshed);
    EXPECT_EQ(race.log().refreshed, (std::vector<int>{0, 0, 0}));
}

/** @brief Tests that a decided race offers the winner's refresh. */
TEST(Medium_RacedSteps, ADecidedRaceOffersTheWinnersRefresh)
{
    RaceOfThree race;
    race.submit(K_RACE_OF_THREE);

    static_cast<void>(race.steps().refreshable()->refresh());

    EXPECT_EQ(race.log().refreshed, (std::vector<int>{0, 1, 0}));
}
