/**************************************************************************/
/* test_recorder_ordered_task.cpp                                         */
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
 * @file test_recorder_ordered_task.cpp
 * @brief Tests when a task that follows another task of a Recorder is launched on the scheduler.
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/sushiruntime.hpp>

#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief How long the first task's work stays open when nothing ends it. */
    constexpr std::chrono::milliseconds K_HELD_OPEN{500};

    /** @brief What the two bodies of one run share. */
    struct Shared
    {
        std::promise<void> release;                 /**< Ended by the second body. */
        std::shared_future<void> released;          /**< What the first task's work waits on. */
        std::atomic<bool> first_ended{false};       /**< Set when the first task's work ends. */
        std::atomic<bool> second_ran_ahead{false};  /**< Whether the second body ran before that. */
        std::atomic<std::size_t> second_events{0};  /**< How many events the second body was handed. */
    };

    /** @brief Runs two tasks over one buffer, with or without the promise, and returns what the second saw. */
    std::shared_ptr<Shared> run_two_tasks(bool promised)
    {
        Runtime& rt = TestSupport::RuntimeEnvironment::layer_runtime(true);
        const Buffer<std::uint32_t> words = rt.buffer<std::uint32_t>(4).value();
        std::shared_ptr<Shared> shared = std::make_shared<Shared>();
        shared->released = shared->release.get_future().share();

        NodeOptions options;
        options.orders_after_dependencies = promised;

        auto graph = rt.graph();
        graph.recorder().task(Access(Reads(), Writes(words)),
            [shared](sycl::queue& queue, const std::vector<sycl::event>& events)
            {
                return queue.submit([&](sycl::handler& handler)
                {
                    handler.depends_on(events);
                    handler.host_task([shared]
                    {
                        static_cast<void>(shared->released.wait_for(K_HELD_OPEN));
                        shared->first_ended.store(true);
                    });
                });
            }, options);
        graph.recorder().task(Access(Reads(words), Writes()),
            [shared](sycl::queue& queue, const std::vector<sycl::event>& events)
            {
                shared->second_ran_ahead.store(!shared->first_ended.load());
                shared->second_events.store(events.size());
                shared->release.set_value();
                return queue.submit([&](sycl::handler& handler)
                {
                    handler.depends_on(events);
                    handler.host_task([] {});
                });
            }, options);
        EXPECT_TRUE(graph.run());
        return shared;
    }
} // namespace

/** @brief Tests that a promised task is launched while its predecessor's work is open, handed that work's event. */
TEST(Medium_RecorderOrderedTask, APromisedTaskIsLaunchedBeforeItsPredecessorEnds)
{
    const std::shared_ptr<Shared> seen = run_two_tasks(true);

    EXPECT_TRUE(seen->second_ran_ahead.load());
    EXPECT_EQ(seen->second_events.load(), 1u);
}

/** @brief Tests that a task without the promise is launched after its predecessor's work ended, handed no event. */
TEST(Medium_RecorderOrderedTask, ATaskWithoutThePromiseWaitsForItsPredecessor)
{
    const std::shared_ptr<Shared> seen = run_two_tasks(false);

    EXPECT_FALSE(seen->second_ran_ahead.load());
    EXPECT_EQ(seen->second_events.load(), 0u);
}