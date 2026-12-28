/**************************************************************************/
/* test_replay_recordings.cpp                                             */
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
 * @file test_replay_recordings.cpp
 * @brief Tests what ReplayRecordings keeps, drops and clears.
 * @see tests/engine/graph/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <memory>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/replay_recordings.hpp>

namespace
{
    using SushiRuntime::Internal::Graph::RecordedSteps;
    using SushiRuntime::Internal::Graph::ReplayRecordings;

    /** @brief Holds a count of steps and replays nothing. */
    class FixedSteps final : public RecordedSteps
    {
        public:
            /** @brief Makes a recording of @p steps steps. */
            explicit FixedSteps(std::size_t steps) noexcept : steps_(steps)
            {

            }

            /** @brief Returns the count it was made with. */
            std::size_t steps() const noexcept override
            {
                return steps_;
            }

            /** @brief Submits nothing; no test calls it. */
            void submit(sycl::queue&, std::size_t) override
            {

            }

            /** @brief Says the recording is current; no test calls it. */
            bool is_current() override
            {
                return true;
            }

        private:
            std::size_t steps_; /**< The steps one submission would run. */
    };

    /** @brief Returns recordings holding a step of one and a launch of four, the launch refused. */
    void fill(ReplayRecordings& recordings)
    {
        recordings.keep_step(std::make_unique<FixedSteps>(1));
        recordings.keep_launch(std::make_unique<FixedSteps>(4));
        recordings.refuse_launch();
    }
} // namespace

/** @brief Tests that new recordings hold nothing and refuse nothing. */
TEST(Small_ReplayRecordings, NewRecordingsHoldNothing)
{
    const ReplayRecordings recordings;

    EXPECT_EQ(recordings.step(), nullptr);
    EXPECT_EQ(recordings.launch(), nullptr);
    EXPECT_EQ(recordings.refusal(), nullptr);
    EXPECT_FALSE(recordings.is_launch_refused());
}

/** @brief Tests that a kept step and a kept launch are returned apart. */
TEST(Small_ReplayRecordings, KeptRecordingsAreReturnedApart)
{
    ReplayRecordings recordings;

    fill(recordings);

    ASSERT_NE(recordings.step(), nullptr);
    ASSERT_NE(recordings.launch(), nullptr);
    EXPECT_EQ(recordings.step()->steps(), 1u);
    EXPECT_EQ(recordings.launch()->steps(), 4u);
}

/** @brief Tests that drop() forgets both recordings and the failed launch, and keeps a refusal. */
TEST(Small_ReplayRecordings, DropForgetsTheRecordingsAndKeepsTheRefusal)
{
    ReplayRecordings recordings;
    fill(recordings);
    recordings.refuse("refused");

    recordings.drop();

    EXPECT_EQ(recordings.step(), nullptr);
    EXPECT_EQ(recordings.launch(), nullptr);
    EXPECT_FALSE(recordings.is_launch_refused());
    EXPECT_STREQ(recordings.refusal(), "refused");
}

/** @brief Tests that clear() forgets the refusal too. */
TEST(Small_ReplayRecordings, ClearForgetsTheRefusalToo)
{
    ReplayRecordings recordings;
    fill(recordings);
    recordings.refuse("refused");

    recordings.clear();

    EXPECT_EQ(recordings.step(), nullptr);
    EXPECT_EQ(recordings.refusal(), nullptr);
    EXPECT_FALSE(recordings.is_launch_refused());
}

/** @brief Tests that mark_rebound() keeps both recordings, forgets a failed launch and marks a reuse. */
TEST(Small_ReplayRecordings, MarkReboundKeepsTheRecordingsForTheNextRun)
{
    ReplayRecordings recordings;
    fill(recordings);

    recordings.mark_rebound();

    EXPECT_NE(recordings.step(), nullptr);
    EXPECT_NE(recordings.launch(), nullptr);
    EXPECT_FALSE(recordings.is_launch_refused());
    EXPECT_TRUE(recordings.is_rebound());
    EXPECT_TRUE(recordings.was_reused());
}

/** @brief Tests that mark_settled() ends the rebound state and keeps the plan's reuse. */
TEST(Small_ReplayRecordings, MarkSettledEndsTheReboundStateOnly)
{
    ReplayRecordings recordings;
    recordings.mark_rebound();

    recordings.mark_settled();

    EXPECT_FALSE(recordings.is_rebound());
    EXPECT_TRUE(recordings.was_reused());
}

/** @brief Tests that drop_step() forgets the step and keeps the launch. */
TEST(Small_ReplayRecordings, DropStepKeepsTheLaunch)
{
    ReplayRecordings recordings;
    fill(recordings);

    recordings.drop_step();

    EXPECT_EQ(recordings.step(), nullptr);
    EXPECT_NE(recordings.launch(), nullptr);
}

/** @brief Tests that clear() forgets the plan's reuse, which a composed plan has not had. */
TEST(Small_ReplayRecordings, ClearForgetsTheReuse)
{
    ReplayRecordings recordings;
    recordings.mark_rebound();

    recordings.clear();

    EXPECT_FALSE(recordings.is_rebound());
    EXPECT_FALSE(recordings.was_reused());
}
