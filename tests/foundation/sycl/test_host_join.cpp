/**************************************************************************/
/* test_host_join.cpp                                                     */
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
 * @file test_host_join.cpp
 * @brief Tests that work of one context waits, through submit_host_join(), for an event of another.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <future>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/sycl/host_join.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>

#include <support/runtime_environment.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Gives the join tests two queues on one device, each in a SYCL context of its own. */
    class Medium_HostJoin : public TestSupport::RuntimeTest
    {
        protected:
            sycl::queue first_{sycl::context(queue().get_device()), queue().get_device()};
            sycl::queue second_{sycl::context(queue().get_device()), queue().get_device()};
    };
}

/** @brief Tests that a copy of one context reads what a held copy of another writes. */
TEST_F(Medium_HostJoin, ACopyOfAnotherContextRunsAfterTheJoinedEvent)
{
    const std::vector<int> source(1, 7);
    std::vector<int> between(1, 0);
    std::vector<int> read(1, 0);
    std::promise<void> gate;
    const sycl::event held = first_.submit([&gate](sycl::handler& handler)
    {
        Detail::enqueue_host_task(handler, [&gate] { gate.get_future().wait(); });
    });

    const sycl::event written = first_.memcpy(between.data(), source.data(), sizeof(int), held);
    const sycl::event joined = Internal::SYCL::submit_host_join(second_, {written});
    sycl::event copied = second_.memcpy(read.data(), between.data(), sizeof(int), joined);
    gate.set_value();
    copied.wait();

    EXPECT_EQ(read[0], 7);
}

/** @brief Tests that a join of no event ends. */
TEST_F(Medium_HostJoin, AJoinOfNoEventEnds)
{
    sycl::event joined = Internal::SYCL::submit_host_join(first_, {});

    joined.wait();

    EXPECT_EQ(joined.get_info<sycl::info::event::command_execution_status>(),
              sycl::info::event_command_status::complete);
}
