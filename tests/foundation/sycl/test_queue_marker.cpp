/**************************************************************************/
/* test_queue_marker.cpp                                                  */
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
 * @file test_queue_marker.cpp
 * @brief Tests that the event of submit_queue_marker() ends after the work submitted before it.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <future>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/sycl/event_wait.hpp>
#include <SushiRuntime/sycl/queue_marker.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>

#include <support/runtime_environment.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Gives the marker tests an in-order queue on the program's device. */
    class Medium_QueueMarker : public TestSupport::RuntimeTest
    {
        protected:
            sycl::queue in_order_{queue().get_context(), queue().get_device(),
                                  sycl::property_list{sycl::property::queue::in_order()}};
    };
} // namespace

/**
 * @brief Tests that the marker is pending while a held host task before it is, and ends after it.
 */
TEST_F(Medium_QueueMarker, TheMarkerEndsAfterTheWorkBeforeIt)
{
    std::promise<void> gate;
    bool worked = false;
    in_order_.submit(
        [&gate, &worked](sycl::handler& handler)
        {
            Detail::enqueue_host_task(handler,
                                      [&gate, &worked]
                                      {
                                          gate.get_future().wait();
                                          worked = true;
                                      });
        });

    sycl::event marker = Internal::SYCL::submit_queue_marker(in_order_);
    const bool pending = Internal::SYCL::is_pending(marker);
    gate.set_value();
    marker.wait();

    EXPECT_TRUE(pending);
    EXPECT_TRUE(worked);
}

/** @brief Tests that the marker of a queue that holds no work ends. */
TEST_F(Medium_QueueMarker, TheMarkerOfAnEmptyQueueEnds)
{
    sycl::event marker = Internal::SYCL::submit_queue_marker(in_order_);

    marker.wait();

    EXPECT_FALSE(Internal::SYCL::is_pending(marker));
}
