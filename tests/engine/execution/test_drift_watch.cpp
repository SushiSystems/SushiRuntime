/**************************************************************************/
/* test_drift_watch.cpp                                                   */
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
 * @file test_drift_watch.cpp
 * @brief Tests DriftWatch, which says when a race's winner has changed speed since it won.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/drift_watch.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    static_assert(DriftWatch::K_SAMPLES == 5, "The tests below state five samples.");

    /** @brief Returns what a watch of a winner of 1000 ns answers to each of @p samples_ns. */
    std::vector<bool> answers_to(const std::vector<std::uint64_t>& samples_ns)
    {
        DriftWatch watch;
        watch.begin(1000, false);
        std::vector<bool> answers;
        for (const std::uint64_t sample_ns : samples_ns)
            answers.push_back(watch.has_drifted_at(sample_ns));
        return answers;
    }
} // namespace

/** @brief Tests that a winner that takes 1.1 times its winning time has not drifted. */
TEST(Small_DriftWatch, ASmallChangeIsNoDrift)
{
    EXPECT_EQ(answers_to({1100, 1100, 1100, 1100, 1100}), std::vector<bool>(5, false));
}

/** @brief Tests that a winner that takes 1.3 times its winning time drifts at the fifth sample. */
TEST(Small_DriftWatch, ASlowerWinnerDriftsAtTheLastSample)
{
    EXPECT_EQ(answers_to({1300, 1300, 1300, 1300, 1300}),
              (std::vector<bool>{false, false, false, false, true}));
}

/**
 * @brief Tests that a winner that takes 0.7 times its winning time drifts too, since the others may
 *        have gained more.
 */
TEST(Small_DriftWatch, AFasterWinnerDriftsToo)
{
    EXPECT_EQ(answers_to({700, 700, 700, 700, 700}),
              (std::vector<bool>{false, false, false, false, true}));
}

/** @brief Tests that two disturbed samples of five are no drift. */
TEST(Small_DriftWatch, TwoDisturbedSamplesAreNoDrift)
{
    EXPECT_EQ(answers_to({1000, 9000, 1000, 9000, 1000}), std::vector<bool>(5, false));
}

/**
 * @brief Tests that each race that keeps its winner doubles the submissions between two samples.
 */
TEST(Small_DriftWatch, AKeptWinnerIsSampledHalfAsOften)
{
    DriftWatch watch;
    watch.begin(1000, false);

    watch.begin(1000, true);

    EXPECT_EQ(watch.interval(), 2 * DriftWatch::K_FIRST_INTERVAL);
}

/** @brief Tests that a race that changes its winner starts the interval again. */
TEST(Small_DriftWatch, ANewWinnerIsSampledAtTheFirstInterval)
{
    DriftWatch watch;
    watch.begin(1000, false);
    watch.begin(1000, true);

    watch.begin(1000, false);

    EXPECT_EQ(watch.interval(), DriftWatch::K_FIRST_INTERVAL);
}

/** @brief Tests that the interval stops growing at its longest. */
TEST(Small_DriftWatch, TheIntervalStopsAtItsLongest)
{
    DriftWatch watch;
    watch.begin(1000, false);
    for (int race = 0; race < 64; ++race)
        watch.begin(1000, true);

    EXPECT_EQ(watch.interval(), DriftWatch::K_LONGEST_INTERVAL);
}
