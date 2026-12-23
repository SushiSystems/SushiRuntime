/**************************************************************************/
/* test_quiescence_latch.cpp                                              */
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
 * @file test_quiescence_latch.cpp
 * @brief Tests QuiescenceLatch: a wait follows the last retire and the drain call the run's end.
 * @see tests/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <thread>

#include <gtest/gtest.h>

#include <SushiRuntime/scheduler/quiescence_latch.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Scheduler;

/** @brief Tests that an empty latch's wait returns at once. */
TEST(Small_QuiescenceLatch, AnEmptyLatchDoesNotWait)
{
    QuiescenceLatch latch;
    bool returned = false;

    latch.wait();
    returned = true;

    EXPECT_TRUE(returned);
}

/** @brief Tests that the waiter wakes only after the last of three units retires. */
TEST(Medium_QuiescenceLatch, TheWaiterWakesAfterTheLastRetire)
{
    QuiescenceLatch latch;
    latch.add(3);
    std::atomic<int> retired{0};
    std::thread worker([&]
    {
        retired.fetch_add(1);
        latch.retire();
        retired.fetch_add(1);
        latch.retire();
        retired.fetch_add(1);
        latch.retire();
    });

    latch.wait();

    EXPECT_EQ(retired.load(), 3) << "the wait returned before every unit retired";
    worker.join();
}

namespace
{
    /** @brief Counts the drain calls it is handed, through the int at @p count. */
    void count_drain(void* count) noexcept
    {
        ++*static_cast<int*>(count);
    }

    /**
     * @brief Ends @p rounds runs on another thread and names the next run's call as each wait returns.
     * @return How many of those calls the end of the run before made.
     */
    int calls_made_by_the_run_before(int rounds)
    {
        int calls = 0;
        for (int round = 0; round < rounds; ++round)
        {
            QuiescenceLatch latch;
            std::atomic<bool> waiting{false};
            latch.add();
            latch.close();
            std::thread worker([&latch, &waiting]
            {
                while (!waiting.load(std::memory_order_acquire))
                    std::this_thread::yield();
                latch.retire();
            });

            waiting.store(true, std::memory_order_release);
            latch.wait();
            latch.set_drain_call(&count_drain, &calls);
            worker.join();
        }
        return calls;
    }
} // namespace

/** @brief Tests that the drain call is made once, by the retire that empties a closed latch. */
TEST(Small_QuiescenceLatch, TheDrainCallIsMadeByTheRetireThatEndsTheRun)
{
    QuiescenceLatch latch;
    int calls = 0;
    latch.set_drain_call(&count_drain, &calls);
    latch.add(2);
    latch.close();

    latch.retire();
    const int after_first = calls;
    latch.retire();

    EXPECT_EQ(after_first, 0);
    EXPECT_EQ(calls, 1);
}

/** @brief Tests that a latch that empties before the run is closed makes no drain call. */
TEST(Small_QuiescenceLatch, Regression_ALatchThatEmptiesDuringTheRunMakesNoDrainCall)
{
    QuiescenceLatch latch;
    int calls = 0;
    latch.set_drain_call(&count_drain, &calls);
    latch.add();
    latch.retire();
    const int during_the_run = calls;

    latch.add();
    latch.close();
    latch.retire();

    EXPECT_EQ(during_the_run, 0);
    EXPECT_EQ(calls, 1);
}

/** @brief Tests that the end of a run leaves the latch empty and open for the next run. */
TEST(Small_QuiescenceLatch, AnEndedRunLeavesTheLatchEmptyAndOpen)
{
    QuiescenceLatch latch;
    int calls = 0;
    latch.set_drain_call(&count_drain, &calls);
    latch.add();
    latch.close();
    latch.retire();

    latch.wait();
    latch.add();
    latch.retire();

    EXPECT_EQ(calls, 1);
}

/** @brief Tests that the end of a run never makes the call named once its wait has returned. */
TEST(Medium_QuiescenceLatch, Regression_TheEndOfARunMakesNoCallOfTheNextRun)
{
    EXPECT_EQ(calls_made_by_the_run_before(500), 0);
}
