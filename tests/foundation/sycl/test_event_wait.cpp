/**************************************************************************/
/* test_event_wait.cpp                                                    */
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
 * @file test_event_wait.cpp
 * @brief Tests the library's waits for a SYCL event on a CPU device, also from many threads.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <exception>
#include <future>
#include <optional>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/sycl/event_wait.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Throws the first asynchronous error of a queue where a wait_and_throw() asks. */
    void rethrow_first(sycl::exception_list errors)
    {
        if (errors.size() != 0)
            std::rethrow_exception(*errors.begin());
    }

    /**
     * @brief Copies 1 to @p count from one USM word to another, a wait after each, and returns
     *        what the other holds last.
     */
    [[nodiscard]] int copy_in_turn(sycl::queue queue, int count)
    {
        int* const words = sycl::malloc_shared<int>(2, queue);
        for (int number = 1; number <= count; ++number)
        {
            words[0] = number;
            sycl::event done = queue.memcpy(words + 1, words, sizeof(int));
            Internal::SYCL::wait(done);
        }
        const int copied = words[1];
        sycl::free(words, queue);
        return copied;
    }

    /** @brief Gives each case one context on a CPU device; skips it where SYCL reports none. */
    class Medium_EventWaitOnACPUDevice : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                const std::vector<sycl::device> devices =
                    sycl::device::get_devices(sycl::info::device_type::cpu);
                if (devices.empty())
                    GTEST_SKIP() << "SYCL reports no CPU device.";
                context_.emplace(devices.front());
            }

            /** @brief Returns a new queue of the device in the one context. */
            [[nodiscard]] sycl::queue queue() const
            {
                return sycl::queue(*context_, context_->get_devices().front(), &rethrow_first);
            }

            /** @brief Runs copy_in_turn() on threads that share two queues; returns each result. */
            [[nodiscard]] std::vector<int> copy_on_threads(std::size_t threads, int count) const
            {
                const std::array<sycl::queue, 2> queues{queue(), queue()};
                std::vector<std::future<int>> running;
                for (std::size_t thread = 0; thread < threads; ++thread)
                    running.push_back(
                        std::async(std::launch::async, copy_in_turn, queues[thread % 2], count));
                std::vector<int> copied;
                for (std::future<int>& result : running)
                    copied.push_back(result.get());
                return copied;
            }

        private:
            std::optional<sycl::context> context_; /**< Empty only in a case SetUp() skips. */
    };
} // namespace

/** @brief Tests that wait() returns once the work behind the event ended. */
TEST_F(Medium_EventWaitOnACPUDevice, WaitReturnsOnceTheWorkEnded)
{
    EXPECT_EQ(copy_in_turn(queue(), 1), 1);
}

/** @brief Tests that wait() of a list returns once the work behind each event ended. */
TEST_F(Medium_EventWaitOnACPUDevice, WaitReturnsOnceEveryEventEnded)
{
    sycl::queue first = queue();
    sycl::queue second = queue();
    const std::array<int, 2> source{3, 5};
    std::array<int, 2> copied{0, 0};

    Internal::SYCL::wait({first.memcpy(&copied[0], &source[0], sizeof(int)),
                          second.memcpy(&copied[1], &source[1], sizeof(int))});

    EXPECT_EQ(copied, source);
}

/** @brief Tests that a wait for an event of no work returns. */
TEST_F(Medium_EventWaitOnACPUDevice, WaitReturnsOnAnEventOfNoWork)
{
    sycl::event none;

    EXPECT_NO_THROW(Internal::SYCL::wait(none));
}

/** @brief Tests that threads that wait at once on two queues of one context all return. */
TEST_F(Medium_EventWaitOnACPUDevice, RegressionThreadsThatWaitAtOnceAllReturn)
{
    EXPECT_EQ(copy_on_threads(8, 2000), std::vector<int>(8, 2000));
}

#if defined(SYCL_IMPLEMENTATION_ONEAPI)
/** @brief Tests that wait_and_throw() on a pending host task raises what the task throws. */
TEST_F(Medium_EventWaitOnACPUDevice, WaitAndThrowRaisesTheErrorOfAPendingHostTask)
{
    sycl::queue own = queue();
    std::promise<void> gate;
    sycl::event failed = own.submit([&gate](sycl::handler& handler)
    {
        Detail::enqueue_host_task(handler, [&gate]
        {
            gate.get_future().wait();
            throw std::runtime_error("refused");
        });
    });
    const std::future<void> opened = std::async(std::launch::async, [&gate] { gate.set_value(); });

    EXPECT_THROW(Internal::SYCL::wait_and_throw(failed), std::runtime_error);
}
#endif
