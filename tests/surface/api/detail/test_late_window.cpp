/**************************************************************************/
/* test_late_window.cpp                                                   */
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
 * @file test_late_window.cpp
 * @brief Tests LateWindow: where each control comes from, which windows fit, and the host's run.
 * @see tests/surface/api/detail/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/detail/device_fault.hpp>
#include <SushiRuntime/api/detail/late_controls.hpp>
#include <SushiRuntime/api/detail/late_window.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>

#include "description_runner.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief Counts the elements every window here is checked against. */
    constexpr std::size_t K_CAPACITY = 8;

    /** @brief Holds one window and whether it lies within K_CAPACITY elements. */
    struct FitRow
    {
        const char* name;  /**< Names the row. */
        std::size_t base;  /**< The window's first element. */
        std::size_t count; /**< The elements of the window. */
        bool fits;         /**< Whether the window fits. */
    };

    /** @brief Returns the indices run_late_window_on_host() visits for @p controls. */
    std::vector<std::size_t> visited(const Detail::LateControls* controls, std::uint32_t* fault)
    {
        std::vector<std::size_t> indices;
        Detail::run_late_window_on_host(controls, K_CAPACITY, fault,
                                        [&indices](std::size_t i) { indices.push_back(i); });
        return indices;
    }
} // namespace

/** @brief Fixture of the fit test; the parameter is the window. */
class Small_LateWindowFit : public ::testing::TestWithParam<FitRow>
{
};

/** @brief Tests that a window fits exactly when it starts and ends within the capacity. */
TEST_P(Small_LateWindowFit, AWindowFitsWhenItStartsAndEndsWithinTheCapacity)
{
    const Detail::LiveRange range{GetParam().base, GetParam().count};

    EXPECT_EQ(Detail::fits_capacity(range, K_CAPACITY), GetParam().fits);
}

INSTANTIATE_TEST_SUITE_P(
    Windows, Small_LateWindowFit,
    ::testing::Values(FitRow{"TheWholeCapacity", 0, 8, true}, FitRow{"UpToTheEnd", 3, 5, true},
                      FitRow{"NothingAtTheEnd", 8, 0, true}, FitRow{"OnePastTheEnd", 4, 5, false},
                      FitRow{"NothingPastTheEnd", 9, 0, false},
                      FitRow{"ACountThatWrapsTheSum", 1, std::numeric_limits<std::size_t>::max(),
                             false}),
    [](const ::testing::TestParamInfo<FitRow>& row) { return std::string(row.param.name); });

/**
 * @brief Tests that a window with neither slots nor words is the count and the base the host holds.
 */
TEST(Small_LateWindow, AHostWindowIsTheCountAndTheBaseTheHostHolds)
{
    Detail::LateWindow window;
    window.count = 5;
    window.base = 2;

    const Detail::LiveRange range = window.live_range(K_CAPACITY);

    EXPECT_EQ(range.base, 2u);
    EXPECT_EQ(range.count, 5u);
}

/** @brief Tests that a window with no count covers the rest of the capacity from the base. */
TEST(Small_LateWindow, NoCountTakesTheRestOfTheCapacity)
{
    Detail::LateWindow window;
    window.base = 3;

    EXPECT_EQ(window.live_range(K_CAPACITY).count, 5u);
}

/**
 * @brief Tests that the words of a recording stand in for the values the host held at the submit.
 */
TEST(Small_LateWindow, TheWordsOfARecordingReplaceTheHostValues)
{
    const std::uint64_t words[] = {1, 4, 2};
    Detail::LateWindow window;
    window.count = 7;
    window.base = 1;
    window.words = words;

    const Detail::LiveRange range = window.live_range(K_CAPACITY);

    EXPECT_EQ(range.base, 2u);
    EXPECT_EQ(range.count, 4u);
}

/**
 * @brief Tests that a device slot stands in for the words of a recording and for the host value.
 */
TEST(Small_LateWindow, ADeviceSlotReplacesTheWordsAndTheHostValue)
{
    const std::uint64_t words[] = {1, 4, 2};
    const std::uint32_t count = 6;
    const std::uint32_t base = 1;
    Detail::LateWindow window;
    window.words = words;
    window.count_slot = &count;
    window.base_slot = &base;

    const Detail::LiveRange range = window.live_range(K_CAPACITY);

    EXPECT_EQ(range.base, 1u);
    EXPECT_EQ(range.count, 6u);
}

/** @brief Tests that the enabled word of a recording says whether the step runs the node. */
TEST(Small_LateWindow, OnlyTheEnabledWordOfARecordingTurnsTheNodeOff)
{
    const std::uint64_t enabled[] = {1, 4, 2};
    const std::uint64_t disabled[] = {0, 4, 2};
    Detail::LateWindow window;

    EXPECT_TRUE(window.is_enabled());
    window.words = enabled;
    EXPECT_TRUE(window.is_enabled());
    window.words = disabled;
    EXPECT_FALSE(window.is_enabled());
}

/** @brief Tests that controls whose Dynamic states no count read as the rest of the capacity. */
TEST(Small_LateWindow, AnUnboundWindowReadsAsTheRestOfTheCapacity)
{
    const std::shared_ptr<Detail::LateControls> controls = Testing::bound_controls(Dynamic());

    EXPECT_EQ(Detail::read_late_window(controls.get()).count, Detail::K_LATE_REST_OF_CAPACITY);
}

/** @brief Tests that the window read from the controls carries the count and the base the Dynamic gave. */
TEST(Small_LateWindow, ABoundWindowCarriesTheCountAndTheBaseItWasGiven)
{
    const std::shared_ptr<Detail::LateControls> controls =
        Testing::bound_controls(sized([] { return std::size_t{4}; }).based_at([] { return std::size_t{1}; }));

    const Detail::LateWindow window = Detail::read_late_window(controls.get());

    EXPECT_EQ(window.count, 4u);
    EXPECT_EQ(window.base, 1u);
}

/** @brief Tests that the host's run of a node visits each element of its window, in order. */
TEST(Small_LateWindow, AHostRunVisitsEachElementOfTheWindow)
{
    std::uint32_t fault[Detail::K_DEVICE_FAULT_WORDS] = {};
    const std::shared_ptr<Detail::LateControls> controls =
        Testing::bound_controls(sized(
                                    []
                                    {
                                        return std::size_t{3};
                                    })
                                    .based_at(
                                        []
                                        {
                                            return std::size_t{2};
                                        }));

    EXPECT_EQ(visited(controls.get(), fault), (std::vector<std::size_t>{2, 3, 4}));
}

/** @brief Tests that the host's run of a node whose window does not fit visits no element. */
TEST(Small_LateWindow, AHostRunOfAWindowThatDoesNotFitVisitsNothing)
{
    std::uint32_t fault[Detail::K_DEVICE_FAULT_WORDS] = {};
    const std::shared_ptr<Detail::LateControls> controls =
        Testing::bound_controls(sized(
                                    []
                                    {
                                        return std::size_t{3};
                                    })
                                    .based_at(
                                        []
                                        {
                                            return std::size_t{6};
                                        }));

    EXPECT_TRUE(visited(controls.get(), fault).empty());
}
